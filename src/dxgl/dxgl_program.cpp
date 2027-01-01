#include <fstream>
#include <sstream>

#include "../dxvk/dxvk_spec_const.h"

#include "dxgl_device.h"
#include "dxgl_program.h"

namespace dxvk {

  /// Built-in shaders have no key, so the name of the empty key is
  /// all they would get. Those are named by their GLSL instead.
  static std::string shaderName(DxvkShader* shader, const std::string& source) {
    if (shader->getShaderKey().type())
      return shader->debugName();

    if (source.empty())
      return "built-in shader";

    Sha1Hash hash = Sha1Hash::compute(source.data(), source.size());
    return DxvkShaderKey(shader->info().stage, hash).toString();
  }


  static uint32_t stageTextureUnits(const gl::Functions& gl, VkShaderStageFlagBits stage) {
    uint32_t index;

    switch (stage) {
      case VK_SHADER_STAGE_VERTEX_BIT:                  index = 0; break;
      case VK_SHADER_STAGE_FRAGMENT_BIT:                index = 1; break;
      case VK_SHADER_STAGE_COMPUTE_BIT:                 index = 2; break;
      case VK_SHADER_STAGE_GEOMETRY_BIT:                index = 3; break;
      case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:    index = 4; break;
      case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: index = 5; break;
      default: return 16;
    }

    // GL guarantees 16 per stage
    return uint32_t(std::max(gl.stageTextureUnits[index], 16));
  }


  GlProgramCache::GlProgramCache(DxvkDevice* device)
  : m_device(device) {
    std::string path = env::getEnvVar("DXVK_STATE_CACHE_PATH");

    if (path.empty())
      path = m_device->config().stateCachePath;

    if (!m_device->config().enableStateCache
     || env::getEnvVar("DXVK_STATE_CACHE") == "0"
     || !m_device->gl().features.programBinary)
      return;

    if (!path.empty() && path.back() != '/' && path.back() != '\\')
      path += '/';

    m_cacheDir = path + env::getExeBaseName() + ".dxgl_cache/";
    env::createDirectory(m_cacheDir);
  }


  GlProgramCache::~GlProgramCache() {
    const gl::Functions& gl = m_device->gl();

    for (auto& p : m_programs) {
      if (p.second->id)
        gl.glDeleteProgram(p.second->id);
      m_device->countPrograms(p.first.cs != nullptr, -1);
    }

    for (auto& p : m_builtins) {
      if (p->id)
        gl.glDeleteProgram(p->id);
    }
  }


  GlProgram* GlProgramCache::getProgram(const GlProgramKey& key) {
    auto entry = m_programs.find(key);

    if (likely(entry != m_programs.end()))
      return entry->second.get();

    auto program = std::make_unique<GlProgram>();
    GlProgram* result = program.get();
    m_programs.emplace(key, std::move(program));
    m_device->countPrograms(key.cs != nullptr, 1);

    std::vector<gl::GlslShader> shaders;
    shaders.reserve(6);

    bool success = true;

    if (key.cs) {
      shaders.emplace_back();
      success = translate(key.cs, key, GlStageOptions(), shaders.back());
    } else {
      // Pre-rasterization stages in order, each reading the
      // varyings of the one before it.
      DxvkShader* chain[] = { key.vs, key.tcs, key.tes, key.gs };
      DxvkShader* last = key.gs ? key.gs : (key.tes ? key.tes : key.vs);

      GlStageOptions stage;

      if (key.fs)
        stage.fragmentInfo = getStageInfo(key.fs);

      if (key.tcs)
        stage.hullInfo = getStageInfo(key.tcs);

      std::string prefix;
      uint32_t provided = 0;

      // D3D9 gives every input of its signature an attribute, used or
      // not. Pack only the ones the shader reads, so that up to the
      // GL attribute limit of them fit whatever their locations are.
      uint32_t vsInputs = 0;

      if (key.vs)
        vsInputs = key.vsInputMask & getStageInfo(key.vs).inputMask;

      result->vsInputMask = vsInputs;

      for (DxvkShader* shader : chain) {
        if (!shader || !success)
          continue;

        if (shader == key.vs) {
          stage.definedInputs = vsInputs;
          stage.outputPrefix  = "dxgl_varying_";
        } else {
          stage.definedInputs = provided;
          stage.inputPrefix   = prefix;
          stage.outputPrefix  = shader == key.gs ? "dxgl_gs_" : (shader == key.tes ? "dxgl_tes_" : "dxgl_tcs_");
        }

        stage.lastStage = shader == last;

        shaders.emplace_back();
        success = translate(shader, key, stage, shaders.back());

        prefix = stage.outputPrefix;
        provided = shaders.back().outputMask;

        // Hull outputs go to the domain shader as they are
        if (shader == key.tcs)
          provided = ~0u;

        if (shader == last)
          setupXfb(*result, shaders.back(), shader);
      }

      if (success && key.fs) {
        stage.definedInputs = key.vs ? provided : 0u;
        stage.inputPrefix   = prefix.empty() ? "dxgl_varying_" : prefix;
        stage.lastStage     = false;

        shaders.emplace_back();
        success = translate(key.fs, key, stage, shaders.back());
      }
    }

    if (!success)
      return result;

    std::vector<const gl::GlslShader*> list;

    for (const auto& s : shaders)
      list.push_back(&s);

    result->valid = linkProgram(*result, list);

    if (result->valid)
      setupInterface(*result, list);

    return result;
  }


  GlProgram* GlProgramCache::createBuiltin(const std::string& vs, const std::string& fs) {
    auto program = std::make_unique<GlProgram>();
    GlProgram* result = program.get();
    m_builtins.push_back(std::move(program));

    gl::GlslShader vsShader;
    vsShader.stage = GL_VERTEX_SHADER;
    vsShader.source = vs;

    gl::GlslShader fsShader;
    fsShader.stage = GL_FRAGMENT_SHADER;
    fsShader.source = fs;

    vsShader.inputs.emplace_back(0, "in_pos");
    vsShader.inputs.emplace_back(1, "in_coord");
    vsShader.inputs.emplace_back(2, "in_color");

    std::vector<const gl::GlslShader*> list = { &vsShader, &fsShader };
    result->valid = linkProgram(*result, list);
    return result;
  }


  void GlProgramCache::forgetShader(DxvkShader* shader) {
    const gl::Functions& gl = m_device->gl();

    for (auto i = m_programs.begin(); i != m_programs.end(); ) {
      const GlProgramKey& key = i->first;

      if (key.vs == shader || key.tcs == shader || key.tes == shader
       || key.gs == shader || key.fs == shader || key.cs == shader) {
        if (i->second->id)
          gl.glDeleteProgram(i->second->id);
        m_device->countPrograms(key.cs != nullptr, -1);
        i = m_programs.erase(i);
      } else {
        i++;
      }
    }
  }


  gl::GlslStageInfo GlProgramCache::getStageInfo(DxvkShader* shader) {
    if (shader->glslSource() == nullptr)
      return gl::GlslStageInfo();

    return shader->glslSource()->stageInfo();
  }


  void GlProgramCache::setupXfb(GlProgram& program, const gl::GlslShader& shader, DxvkShader* source) {
    if (shader.xfbOutputs.empty())
      return;

    program.hasXfb = true;
    // GL_POINTS is zero, so only geometry shaders set a primitive
    program.xfbPrimitive = shader.stage == GL_GEOMETRY_SHADER ? shader.outputPrimitive : XfbPrimitiveFromDraw;
    program.rasterizerDiscard = source->info().xfbRasterizedStream < 0;
    program.xfbRasterizedStream = source->info().xfbRasterizedStream;

    for (uint32_t i = 0; i < 4; i++)
      program.xfbStrides[i] = shader.xfbStrides[i];

    // D3D writes each buffer from a single stream
    for (const auto& out : shader.xfbOutputs) {
      if (out.buffer < 4)
        program.xfbBufferStreams[out.buffer] = out.stream;
    }
  }


  bool GlProgramCache::translate(DxvkShader* shader, const GlProgramKey& key,
      const GlStageOptions& stageOptions, gl::GlslShader& result) {
    const gl::Functions& gl = m_device->gl();
    const DxvkShaderCreateInfo& info = shader->info();

    gl::GlslOptions options;

    if (info.stage == VK_SHADER_STAGE_COMPUTE_BIT || (gl.mode == gl::Mode::Main && gl.hasVersion(4, 3)))
      options.dialect = gl::GlslDialect::Glsl430;
    else if (gl.mode == gl::Mode::Main)
      options.dialect = gl::GlslDialect::Glsl330;
    else
      options.dialect = gl::GlslDialect::Glsl120;

    options.drawParameters     = gl.hasExtension("GL_ARB_shader_draw_parameters") || gl.hasVersion(4, 6);
    options.viewportLayerArray = gl.features.viewportLayerArray;
    options.cullDistance       = gl.features.cullDistance;
    options.stencilExport      = gl.features.stencilExport;
    options.textureSamples     = gl.hasExtension("GL_ARB_shader_texture_image_samples") || gl.hasVersion(4, 5);
    options.derivativeControl  = gl.features.derivativeControl;
    options.storageBuffers     = gl.features.storageBuffer;
    options.emulateSwizzle     = !gl.features.textureSwizzle;
    options.emulateSigned      = gl.mode != gl::Mode::Main && !gl.features.textureSnorm;
    options.queryLevels        = gl.hasVersion(4, 3) || gl.hasExtension("GL_ARB_texture_query_levels");
    options.gpuShader4         = gl.features.gpuShader4;

    for (uint32_t entry : key.imageFormats) {
      if (entry)
        options.imageFormats.emplace_back(entry >> 16, entry & 0xffffu);
    }

    options.clipControl   = gl.features.clipControl;
    options.definedInputs = stageOptions.definedInputs;
    options.inputPrefix   = stageOptions.inputPrefix;
    options.outputPrefix  = stageOptions.outputPrefix;
    options.lastStage     = stageOptions.lastStage;
    options.outputInterpolation = stageOptions.fragmentInfo.inputInterpolation;
    options.rasterizedStream = info.xfbRasterizedStream;
    options.tessSpacing     = stageOptions.hullInfo.tessSpacing;
    options.tessVertexOrder = stageOptions.hullInfo.tessVertexOrder;
    options.tessPointMode   = stageOptions.hullInfo.tessPointMode;
    options.dualSource    = key.dualSource != 0;
    options.alphaToCoverage = key.alphaToCoverage != 0;
    options.maxUniformBlockSize = uint32_t(std::max(gl.maxUniformBlockSize, 16384));
    options.maxVertexAttribs = uint32_t(std::clamp(gl.maxVertexAttribs, 16, 32));
    options.maxSamplers = stageTextureUnits(gl, info.stage);
    options.bindlessTextures = gl.features.bindlessTexture && options.dialect == gl::GlslDialect::Glsl430;

    // Same spec constants DxvkGraphicsPipeline passes.
    uint32_t bit = 0;

    auto addSlots = [&] (DxvkShader* s) {
      if (!s)
        return;

      const DxvkShaderCreateInfo& si = s->info();

      // Like the Vulkan pipelines, only pass unbound slots. Some
      // internal shaders reuse these IDs for their own constants,
      // which have to keep their default.
      for (uint32_t i = 0; i < si.resourceSlotCount; i++, bit++) {
        bool bound = bit < 256 ? ((key.boundMask[bit / 64] >> (bit % 64)) & 1) : true;

        if (!bound)
          options.specValues.emplace_back(si.resourceSlots[i].slot, 0u);
      }
    };

    addSlots(key.vs);
    addSlots(key.tcs);
    addSlots(key.tes);
    addSlots(key.gs);
    addSlots(key.fs);
    addSlots(key.cs);

    for (uint32_t i = 0; i < MaxNumSpecConstants; i++)
      options.specValues.emplace_back(getSpecId(i), key.specConstants[i]);

    options.specValues.emplace_back(uint32_t(DxvkSpecConstantId::RasterizerSampleCount), key.sampleCount);

    for (uint32_t i = 0; i < MaxNumRenderTargets; i++) {
      uint32_t swizzle = key.rtSwizzles[i] ? key.rtSwizzles[i] : 0x3210u;
      options.specValues.emplace_back(uint32_t(DxvkSpecConstantId::ColorComponentMappings) + i, swizzle);
    }

    // Every shader the GL backend runs carries its GLSL source
    if (shader->glslSource() == nullptr) {
      Logger::err(str::format("GL: ", shaderName(shader, std::string()), " has no GLSL source"));
      return false;
    }

    if (!shader->glslSource()->translate(options, result)) {
      Logger::err(str::format("GL: Failed to translate ", shaderName(shader, std::string()), ": ", result.error));
      return false;
    }

    std::string name = shaderName(shader, result.source);

    if (Logger::logLevel() <= LogLevel::Trace)
      Logger::trace(str::format("GL: Translated ", name, ":\n", result.source));

    // The GLSL depends on the state the program is made for, so
    // each version gets its own file
    const std::string& dumpPath = m_device->config().shaderDumpPath;

    if (!dumpPath.empty()) {
      std::string file = name;

      if (shader->getShaderKey().type()) {
        Sha1Hash hash = Sha1Hash::compute(result.source.data(), result.source.size());
        file = str::format(file, "_", hash.toString());
      }

      std::ofstream dumpStream(str::topath(str::format(dumpPath, "/", file, ".glsl").c_str()).c_str(),
        std::ios_base::binary | std::ios_base::trunc);
      dumpStream << result.source;
    }

    // Without texture handles the link fails, say why
    if (result.samplerUnits > options.maxSamplers) {
      Logger::warn(str::format("GL: ", name, " needs ", result.samplerUnits,
        " texture units, the driver has ", options.maxSamplers,
        options.bindlessTextures ? "" : " and no GL_ARB_bindless_texture"));
    }

    return true;
  }


  GLuint GlProgramCache::compileShader(GLenum stage, const std::string& source) {
    const gl::Functions& gl = m_device->gl();

    GLuint shader = gl.glCreateShader(stage);
    const char* src = source.c_str();
    gl.glShaderSource(shader, 1, &src, nullptr);
    gl.glCompileShader(shader);

    GLint status = GL_FALSE;
    gl.glGetShaderiv(shader, GL_COMPILE_STATUS, &status);

    if (status != GL_TRUE) {
      GLint length = 0;
      gl.glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);

      std::string log(size_t(std::max(length, 1)), '\0');
      gl.glGetShaderInfoLog(shader, length, nullptr, log.data());

      Logger::err(str::format("GL: Shader compilation failed:\n", log));
      Logger::err(str::format("GL: Source:\n", source));

      gl.glDeleteShader(shader);
      return 0;
    }

    return shader;
  }


  bool GlProgramCache::linkProgram(GlProgram& program, const std::vector<const gl::GlslShader*>& shaders) {
    const gl::Functions& gl = m_device->gl();

    std::stringstream sources;

    // Attribute bindings and the stream output layout are set before
    // linking and are not in the source, two programs differing only
    // there must not share a binary
    for (auto s : shaders) {
      sources << s->source;

      for (const auto& input : s->inputs)
        sources << "\n#attrib " << input.first << " " << input.second;

      for (const auto& out : s->xfbOutputs)
        sources << "\n#xfb " << out.name << " " << out.buffer << " " << out.offset << " " << out.components << " " << out.stream;
    }

    for (uint32_t stride : program.xfbStrides)
      sources << "\n#stride " << stride;

    Sha1Hash sourceHash = Sha1Hash::compute(sources.str().data(), sources.str().size());
    std::string hashStr = sourceHash.toString();
    size_t hash = std::hash<std::string>()(hashStr);

    program.id = gl.glCreateProgram();

    if (loadBinary(program, hash, hashStr))
      return true;

    std::vector<GLuint> objects;

    for (auto s : shaders) {
      GLuint object = compileShader(s->stage, s->source);

      if (!object) {
        for (GLuint o : objects)
          gl.glDeleteShader(o);
        return false;
      }

      gl.glAttachShader(program.id, object);
      objects.push_back(object);

      // No layout qualifiers in GLSL 1.20.
      for (const auto& input : s->inputs)
        gl.glBindAttribLocation(program.id, input.first, input.second.c_str());
    }

    if (gl.features.programBinary)
      gl.glProgramParameteri(program.id, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);

    for (auto s : shaders) {
      if (!s->xfbOutputs.empty())
        setupXfbVaryings(program, *s);
    }

    gl.glLinkProgram(program.id);

    for (GLuint o : objects) {
      gl.glDetachShader(program.id, o);
      gl.glDeleteShader(o);
    }

    GLint status = GL_FALSE;
    gl.glGetProgramiv(program.id, GL_LINK_STATUS, &status);

    if (status != GL_TRUE) {
      GLint length = 0;
      gl.glGetProgramiv(program.id, GL_INFO_LOG_LENGTH, &length);

      std::string log(size_t(std::max(length, 1)), '\0');
      gl.glGetProgramInfoLog(program.id, length, nullptr, log.data());

      Logger::err(str::format("GL: Program link failed:\n", log));

      for (auto s : shaders)
        Logger::err(str::format("GL: Source:\n", s->source));

      return false;
    }

    storeBinary(program, hash, hashStr);
    return true;
  }


  void GlProgramCache::setupXfbVaryings(GlProgram& program, const gl::GlslShader& shader) {
    const gl::Functions& gl = m_device->gl();

    if (!gl.features.transformFeedback)
      return;

    auto outputs = shader.xfbOutputs;

    std::sort(outputs.begin(), outputs.end(), [] (const auto& a, const auto& b) {
      return a.buffer != b.buffer ? a.buffer < b.buffer : a.offset < b.offset;
    });

    // Gaps and several buffers need ARB_transform_feedback3. Without
    // it, only one tightly packed buffer works.
    std::vector<std::string> names;
    bool exact = outputs.front().buffer == 0;
    uint32_t buffer = 0;
    uint32_t offset = 0;

    auto skip = [&] (uint32_t words) {
      while (words) {
        uint32_t n = std::min(words, 4u);
        names.push_back("gl_SkipComponents" + std::to_string(n));
        words -= n;
      }
    };

    for (const auto& out : outputs) {
      // GL counts buffers by the gl_NextBuffer entries before them,
      // so buffers the shader leaves out still get one each
      while (buffer < out.buffer) {
        if (program.xfbStrides[buffer] > offset)
          skip((program.xfbStrides[buffer] - offset) / 4);

        names.push_back("gl_NextBuffer");
        exact = false;
        buffer += 1;
        offset = 0;
      }

      if (out.offset > offset) {
        skip((out.offset - offset) / 4);
        exact = false;
      }

      names.push_back(out.name);
      offset = out.offset + out.components * 4;
    }

    if (program.xfbStrides[buffer] > offset) {
      skip((program.xfbStrides[buffer] - offset) / 4);
      exact = false;
    }

    if (!exact && !gl.features.transformFeedback3) {
      names.clear();

      for (const auto& out : outputs)
        names.push_back(out.name);

      Logger::warn("GL: Stream output layout needs ARB_transform_feedback3, capturing packed");
    }

    std::vector<const GLchar*> ptrs;

    for (const auto& name : names)
      ptrs.push_back(name.c_str());

    gl.glTransformFeedbackVaryings(program.id, GLsizei(ptrs.size()), ptrs.data(), GL_INTERLEAVED_ATTRIBS);
  }


  void GlProgramCache::setupInterface(GlProgram& program, const std::vector<const gl::GlslShader*>& shaders) {
    const gl::Functions& gl = m_device->gl();

    gl.glUseProgram(program.id);

    // One texture unit per texture and sampler pair. DXSO declares a
    // sampler per texture type for each slot, but only the one the spec
    // constants pick is live, so those share a unit.
    std::vector<std::pair<uint32_t, uint32_t>> samplerSlots;
    GLuint blockBinding = 0;
    GLuint imageUnit = 0;
    GLuint storageBinding = 0;

    auto unitForSlot = [&samplerSlots] (uint32_t slot, uint32_t samplerSlot) {
      for (uint32_t i = 0; i < samplerSlots.size(); i++) {
        if (samplerSlots[i].first == slot && samplerSlots[i].second == samplerSlot)
          return GLint(i);
      }

      samplerSlots.emplace_back(slot, samplerSlot);
      return GLint(samplerSlots.size() - 1);
    };

    auto addRange = [&] (const gl::GlslResource& res) {
      GLint location = gl.glGetUniformLocation(program.id, (res.name + "_range").c_str());

      if (location >= 0)
        program.ranges.push_back({ res.slot, location });
    };

    for (auto s : shaders) {
      for (const auto& res : s->resources) {
        switch (res.kind) {
          case gl::GlslResourceKind::Sampler:
          case gl::GlslResourceKind::TexelBuffer: {
            GLint location = gl.glGetUniformLocation(program.id, res.name.c_str());

            // Size queries only read the range uniform, the buffer
            // texture itself may be gone from the program
            if (res.range)
              addRange(res);

            if (location < 0)
              break;

            if (res.bindless) {
              program.handles.push_back({ res.slot, res.samplerSlot, location, res.target, 0 });
              break;
            }

            GLint unit = unitForSlot(res.slot, res.samplerSlot);
            gl.glUniform1i(location, unit);

            bool known = false;
            for (const auto& b : program.samplers)
              known |= b.unit == unit;

            if (!known)
              program.samplers.push_back({ res.slot, res.samplerSlot, unit, res.kind == gl::GlslResourceKind::TexelBuffer, res.target });
          } break;

          case gl::GlslResourceKind::UniformBlock: {
            GLuint index = gl.glGetUniformBlockIndex(program.id, res.name.c_str());

            if (index == GL_INVALID_INDEX)
              break;

            gl.glUniformBlockBinding(program.id, index, blockBinding);
            program.blocks.push_back({ res.slot, blockBinding });
            blockBinding += 1;
          } break;

          case gl::GlslResourceKind::UniformArray: {
            GlProgram::ArrayBinding binding;
            binding.slot      = res.slot;
            binding.locationF = gl.glGetUniformLocation(program.id, (res.name + "_f").c_str());
            binding.locationI = gl.glGetUniformLocation(program.id, (res.name + "_i").c_str());
            binding.vec4Count = res.vec4Count;
            binding.version   = 0;

            if (binding.locationF >= 0 || binding.locationI >= 0)
              program.arrays.push_back(binding);
          } break;

          case gl::GlslResourceKind::StorageImage: {
            GLint location = gl.glGetUniformLocation(program.id, res.name.c_str());

            if (res.range)
              addRange(res);

            if (location < 0)
              break;

            gl.glUniform1i(location, GLint(imageUnit));
            program.images.push_back({ res.slot, imageUnit, res.buffer, res.target });
            imageUnit += 1;
          } break;

          case gl::GlslResourceKind::StorageBuffer: {
            GLuint index = gl.glGetProgramResourceIndex(program.id, GL_SHADER_STORAGE_BLOCK, res.name.c_str());

            if (index == GL_INVALID_INDEX)
              break;

            gl.glShaderStorageBlockBinding(program.id, index, storageBinding);
            program.storage.push_back({ res.slot, storageBinding });
            storageBinding += 1;
          } break;

          case gl::GlslResourceKind::TextureSamples: {
            GLint location = gl.glGetUniformLocation(program.id, res.name.c_str());

            if (location >= 0)
              program.sampleCounts.push_back({ res.slot, location });
          } break;

          case gl::GlslResourceKind::TextureLevels: {
            GLint location = gl.glGetUniformLocation(program.id, res.name.c_str());

            if (location >= 0)
              program.levelCounts.push_back({ res.slot, location });
          } break;

          case gl::GlslResourceKind::TextureSwizzle: {
            GLint matrix = gl.glGetUniformLocation(program.id, res.name.c_str());
            GLint constant = gl.glGetUniformLocation(program.id, (res.name + "c").c_str());

            if (matrix >= 0 || constant >= 0)
              program.swizzles.push_back({ res.slot, matrix, constant });
          } break;

          case gl::GlslResourceKind::TextureSign: {
            GLint scale = gl.glGetUniformLocation(program.id, res.name.c_str());
            GLint bias = gl.glGetUniformLocation(program.id, (res.name + "c").c_str());

            if (scale >= 0 || bias >= 0)
              program.signs.push_back({ res.slot, scale, bias });
          } break;

          case gl::GlslResourceKind::TextureSize: {
            GLint location = gl.glGetUniformLocation(program.id, res.name.c_str());

            if (location >= 0)
              program.sizes.push_back({ res.slot, location });
          } break;
        }
      }

      program.pushVec4Count = std::max(program.pushVec4Count, s->pushVec4Count);

      program.flatColors |= s->flatColors;

      if (s->clipPlaneSlot != ~0u) {
        program.clipPlaneSlot  = s->clipPlaneSlot;
        program.clipPlaneCount = s->clipPlaneCount;
      }
    }

    // GL numbers these across all stages, D3D per stage
    bool fits = GLint(samplerSlots.size()) <= std::min(gl.maxTextureUnits, GLint(MaxGlBindings))
             && GLint(blockBinding) <= std::min(gl.maxUniformBufferBindings, GLint(MaxGlBindings))
             && GLint(storageBinding) <= std::min(gl.maxStorageBufferBindings, GLint(MaxGlBindings))
             && GLint(imageUnit) <= gl.maxImageUnits;

    if (!fits) {
      static bool s_warned = false;

      if (!std::exchange(s_warned, true)) {
        Logger::warn(str::format("GL: Program needs ", samplerSlots.size(), " texture units, ", blockBinding,
          " uniform and ", storageBinding, " storage bindings and ", imageUnit, " image units, more than the driver has"));
      }
    }

    program.pushLocationF    = gl.glGetUniformLocation(program.id, "dxgl_pc_f");
    program.pushLocationI    = gl.glGetUniformLocation(program.id, "dxgl_pc_i");
    program.posFixupLocation = gl.glGetUniformLocation(program.id, "dxgl_pos_fixup");
    program.drawParamsLocation = gl.glGetUniformLocation(program.id, "dxgl_draw_params");
  }


  bool GlProgramCache::loadBinary(GlProgram& program, size_t hash, const std::string& sourceHash) {
    if (m_cacheDir.empty())
      return false;

    const gl::Functions& gl = m_device->gl();

    std::ifstream file(str::topath((m_cacheDir + sourceHash + ".bin").c_str()).c_str(), std::ios::binary);

    if (!file)
      return false;

    GLenum format = 0;
    file.read(reinterpret_cast<char*>(&format), sizeof(format));

    std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    if (data.empty())
      return false;

    gl.glProgramBinary(program.id, format, data.data(), GLsizei(data.size()));

    // Binaries from another driver version get rejected,
    // just compile from source then.
    GLint status = GL_FALSE;
    gl.glGetProgramiv(program.id, GL_LINK_STATUS, &status);
    return status == GL_TRUE;
  }


  void GlProgramCache::storeBinary(GlProgram& program, size_t hash, const std::string& sourceHash) {
    if (m_cacheDir.empty())
      return;

    const gl::Functions& gl = m_device->gl();

    GLint length = 0;
    gl.glGetProgramiv(program.id, GL_PROGRAM_BINARY_LENGTH, &length);

    if (length <= 0)
      return;

    std::vector<char> data(static_cast<size_t>(length));
    GLenum format = 0;
    gl.glGetProgramBinary(program.id, length, nullptr, &format, data.data());

    std::ofstream file(str::topath((m_cacheDir + sourceHash + ".bin").c_str()).c_str(), std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(&format), sizeof(format));
    file.write(data.data(), data.size());
  }

}

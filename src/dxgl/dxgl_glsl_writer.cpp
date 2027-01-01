#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#include "dxgl_glsl_writer.h"

namespace dxvk::gl {

  GlslWriter::GlslWriter(
          GLenum              stage,
    const GlslOptions&        options,
          GlslShader&         result)
  : m_stage(stage), m_options(options), m_result(result) {
    m_result.stage = stage;

    for (const auto& spec : options.specValues)
      m_specValues[spec.first] = spec.second;
  }


  uint32_t GlslWriter::specValue(uint32_t id, uint32_t defaultValue) const {
    auto entry = m_specValues.find(id);
    return entry != m_specValues.end() ? entry->second : defaultValue;
  }


  bool GlslWriter::require(const char* ext) {
    if (legacy())
      return false;

    if (m_options.dialect != GlslDialect::Glsl430)
      m_extensions.insert(ext);

    return true;
  }


  std::string GlslWriter::floatLiteral(float value) const {
    if (std::isinf(value)) {
      if (legacy())
        return value > 0.0f ? "3.402823466e+38" : "-3.402823466e+38";
      return value > 0.0f ? "uintBitsToFloat(0x7f800000u)" : "uintBitsToFloat(0xff800000u)";
    }

    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));

    // Compilers may flush denormal literals to zero, keep their bits
    bool denormal = !(bits & 0x7f800000u) && (bits & 0x007fffffu);

    if (std::isnan(value) || denormal) {
      if (legacy())
        return "0.0";

      char hex[32];
      std::snprintf(hex, sizeof(hex), "uintBitsToFloat(0x%08xu)", bits);
      return hex;
    }

    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.9g", value);
    std::string result = buffer;

    if (result.find_first_of(".eE") == std::string::npos)
      result += ".0";

    return result;
  }


  std::string GlslWriter::vertexInput(uint32_t location) {
    return vertexInput(location, "vec4");
  }


  std::string GlslWriter::vertexInput(uint32_t location, const std::string& type) {
    std::string name = "dxgl_in_" + std::to_string(location);

    if (!m_declaredInputs.insert(location).second)
      return name;

    // Missing inputs read zero, like on Vulkan
    bool defined = location < 32 && (m_options.definedInputs & (1u << location));
    uint32_t attribIndex = 0;

    if (defined) {
      attribIndex = getAttribIndex(m_options.definedInputs, location);
      defined = attribIndex < m_options.maxVertexAttribs;
    }

    if (!defined) {
      m_decls << type << " " << name << " = " << type << "(0);\n";
      return name;
    }

    if (legacy())
      m_decls << "attribute " << type << " " << name << ";\n";
    else
      m_decls << "layout(location = " << attribIndex << ") in " << type << " " << name << ";\n";

    m_result.inputs.emplace_back(attribIndex, name);
    return name;
  }


  std::string GlslWriter::legacyFlatColor(uint32_t location, bool input, bool flat) {
    // Without flat qualifiers, glShadeModel still flattens the
    // built-in colors, which D3D9 flat shading is limited to
    if (!legacy() || m_options.gpuShader4 || location >= 32)
      return std::string();

    uint32_t mask = 0;

    if (input) {
      if (!flat)
        return std::string();

      for (uint32_t i = 0; i < 32; i++) {
        if (m_options.outputInterpolation[i] & GlslInterpolationFlat)
          mask |= 1u << i;
      }

      mask |= 1u << location;
    } else if (m_options.lastStage) {
      for (uint32_t i = 0; i < 32; i++) {
        if (m_options.outputInterpolation[i] & GlslInterpolationFlat)
          mask |= 1u << i;
      }
    }

    if (!(mask & (1u << location)))
      return std::string();

    uint32_t rank = bit::popcnt(mask & ((1u << location) - 1u));

    if (rank >= 2)
      return std::string();

    m_result.flatColors = true;

    if (input)
      return rank ? "gl_SecondaryColor" : "gl_Color";

    return rank ? "gl_FrontSecondaryColor" : "gl_FrontColor";
  }


  std::string GlslWriter::qualifiers(uint8_t bits, bool input, uint32_t location) {
    // Interpolation qualifiers need GLSL 1.30. They only go on fragment
    // inputs and the outputs that feed them, which have to match up to
    // GLSL 4.40. Legacy mode gets flat from EXT_gpu_shader4.
    if (!input) {
      if (!m_options.lastStage || location >= 32)
        return std::string();

      bits = m_options.outputInterpolation[location];
    }

    if (legacy()) {
      if (!(bits & GlslInterpolationFlat) || !m_options.gpuShader4)
        return std::string();

      m_extensions.insert("GL_EXT_gpu_shader4");
      return "flat ";
    }

    if ((bits & GlslInterpolationSample) && !require("GL_ARB_gpu_shader5"))
      m_extensions.insert("GL_ARB_sample_shading");

    std::string q;
    if (bits & GlslInterpolationFlat)          q += "flat ";
    if (bits & GlslInterpolationNoPerspective) q += "noperspective ";
    if (bits & GlslInterpolationCentroid)      q += "centroid ";
    if (bits & GlslInterpolationSample)        q += "sample ";
    return q;
  }


  std::string GlslWriter::varyingIn(uint32_t location, uint8_t interpolation) {
    bool defined = location < 32 && (m_options.definedInputs & (1u << location));

    if (!defined)
      return "vec4(0)";

    // The flat colors of legacy mode share the one interpolation
    // setting of the fragment shader, the first two flat inputs get it
    std::string builtin = m_stage == GL_FRAGMENT_SHADER
      ? legacyFlatColor(location, true, interpolation & GlslInterpolationFlat)
      : std::string();

    if (!builtin.empty())
      return builtin;

    std::string name = m_options.inputPrefix + std::to_string(location);

    if (m_declaredVaryings.insert(location).second) {
      m_decls << qualifiers(interpolation, true, location)
              << (legacy() ? "varying " : "in ") << "vec4 " << name << ";\n";
    }

    return name;
  }


  std::string GlslWriter::varyingOut(uint32_t location) {
    if (location < 32)
      m_result.outputMask |= 1u << location;

    std::string builtin = legacyFlatColor(location, false, false);

    if (!builtin.empty())
      return builtin;

    std::string name = m_options.outputPrefix + std::to_string(location);

    if (m_declaredOutputs.insert(location).second) {
      m_decls << qualifiers(0, false, location)
              << (legacy() ? "varying " : "out ") << "vec4 " << name << ";\n";
    }

    return name;
  }


  std::string GlslWriter::fragmentOutput(uint32_t location) {
    return fragmentOutput(location, "vec4");
  }


  std::string GlslWriter::fragmentOutput(uint32_t location, const std::string& type) {
    uint32_t index = 0;

    // Second dual source output goes to index 1 of location 0
    if (m_options.dualSource && location == 1) {
      location = 0;
      index = 1;
      m_result.dualSource = true;
    }

    std::string name = legacy()
      ? "gl_FragData[" + std::to_string(location) + "]"
      : "dxgl_out_" + std::to_string(location) + (index ? "_1" : "");

    if (location == 0 && !index && type == "vec4")
      m_fragOut0 = name;

    if (!legacy() && m_declaredOutputs.insert(location | (index << 8)).second) {
      m_decls << "layout(location = " << location;
      if (index)
        m_decls << ", index = " << index;
      m_decls << ") out " << type << " " << name << ";\n";

      m_result.outputs.emplace_back(location, name);
    }

    return name;
  }


  std::string GlslWriter::uniformArray(uint32_t slot, uint32_t vec4Count, bool integer, const std::string& index, bool forceFlat) {
    auto entry = m_arrays.find(slot);
    size_t resourceIndex;

    if (entry == m_arrays.end()) {
      bool flat = legacy() || forceFlat;

      GlslResource res;
      res.slot = slot;
      res.kind = flat ? GlslResourceKind::UniformArray : GlslResourceKind::UniformBlock;
      res.name = (flat ? "dxgl_ua" : "dxgl_ub") + std::to_string(slot);
      res.vec4Count = std::max(vec4Count, 1u);

      resourceIndex = m_result.resources.size();
      m_result.resources.push_back(res);
      m_arrays.emplace(slot, resourceIndex);
    } else {
      resourceIndex = entry->second;
    }

    GlslResource& res = m_result.resources[resourceIndex];

    if (res.kind == GlslResourceKind::UniformArray) {
      if (integer)
        res.usesInt = true;
      else
        res.usesFloat = true;

      return res.name + (integer ? "_i[" : "_f[") + index + "]";
    }

    // The block holds both views of the same vec4s, std140 does not
    // let one array overlap another, so integer reads take the bits
    // of the float array.
    if (integer && !res.usesInt) {
      res.usesInt = true;
    } else if (!integer && !res.usesFloat) {
      res.usesFloat = true;
    }

    std::string inst = "dxgl_ubi" + std::to_string(slot);
    std::string value = inst + ".m0[" + index + "]";
    return integer ? "floatBitsToInt(" + value + ")" : value;
  }


  std::string GlslWriter::uniformFloat(uint32_t slot, uint32_t vec4Count, const std::string& index) {
    return uniformArray(slot, vec4Count, false, index);
  }


  std::string GlslWriter::uniformInt(uint32_t slot, uint32_t vec4Count, const std::string& index) {
    return uniformArray(slot, vec4Count, true, index);
  }


  bool GlslWriter::storageBuffers() {
    return m_options.storageBuffers && gpuShader5();
  }


  std::string GlslWriter::storageFloat(uint32_t slot, const std::string& index) {
    // Without storage buffers, read only ones are plain uniform
    // arrays as large as a uniform block
    if (!storageBuffers())
      return uniformArray(slot, m_options.maxUniformBlockSize / 16, false, index, true);

    std::string block = "dxgl_sb" + std::to_string(slot);
    std::string inst = "dxgl_sbi" + std::to_string(slot);

    if (m_declaredUniforms.insert(block).second) {
      m_decls << "layout(std430) buffer " << block << " {\n  vec4 m0[];\n} " << inst << ";\n";

      GlslResource res;
      res.slot = slot;
      res.kind = GlslResourceKind::StorageBuffer;
      res.name = block;
      m_result.resources.push_back(res);
    }

    return inst + ".m0[" + index + "]";
  }


  std::string GlslWriter::pushFloat(uint32_t byteOffset, uint32_t components) {
    m_result.pushUsesFloat = true;
    return pushValue("dxgl_pc_f", "vec", byteOffset, components);
  }


  std::string GlslWriter::pushInt(uint32_t byteOffset, uint32_t components) {
    m_result.pushUsesInt = true;
    return pushValue("dxgl_pc_i", "ivec", byteOffset, components);
  }


  std::string GlslWriter::pushValue(const char* array, const char* vecType, uint32_t byteOffset, uint32_t components) {
    // Both stages declare this array and GL wants them to match,
    // so always cover the whole push constant range.
    m_result.pushVec4Count = std::max(m_result.pushVec4Count, std::max(8u, (byteOffset + 4 * components + 15) / 16));

    uint32_t component = (byteOffset % 16) / 4;
    std::string base = std::string(array) + "[" + std::to_string(byteOffset / 16) + "]";

    // Values that cross a vec4 boundary take their parts from both
    if (component + components > 4) {
      std::string next = std::string(array) + "[" + std::to_string(byteOffset / 16 + 1) + "]";
      std::string first = std::string(".") + std::string("xyzw").substr(component, 4 - component);
      std::string second = std::string(".") + std::string("xyzw").substr(0, component + components - 4);
      return vecType + std::to_string(components) + "(" + base + first + ", " + next + second + ")";
    }

    return base + "." + std::string("xyzw").substr(component, components);
  }


  std::string GlslWriter::sampler(uint32_t slot, GLenum target, bool shadow) {
    std::string name = "dxgl_s" + std::to_string(slot);

    if (!m_declaredUniforms.insert(name).second)
      return name;

    std::string type;

    switch (target) {
      case GL_TEXTURE_3D:       type = "sampler3D";   break;
      case GL_TEXTURE_CUBE_MAP: type = "samplerCube"; break;
      default:                  type = "sampler2D";   break;
    }

    // No cube map depth comparisons in GLSL 1.20, those
    // lookups compare the depth themselves
    if (shadow && target != GL_TEXTURE_3D && !(legacy() && target == GL_TEXTURE_CUBE_MAP))
      type += "Shadow";

    m_decls << "uniform " << type << " " << name << ";\n";
    m_samplerSlots[name] = slot;

    GlslResource res;
    res.slot = slot;
    res.samplerSlot = slot;
    res.kind = GlslResourceKind::Sampler;
    res.name = name;
    res.target = target;
    m_result.resources.push_back(res);
    m_result.samplerUnits += 1;
    return name;
  }


  std::string GlslWriter::swizzleUniform(const std::string& sampler, const std::string& value) {
    if (!m_options.emulateSwizzle)
      return signUniform(sampler, value);

    std::string name = sampler + "_swz";

    if (m_declaredUniforms.insert(name).second) {
      m_decls << "uniform mat4 " << name << ";\n";
      m_decls << "uniform vec4 " << name << "c;\n";

      GlslResource res;
      res.slot = m_samplerSlots[sampler];
      res.kind = GlslResourceKind::TextureSwizzle;
      res.name = name;
      m_result.resources.push_back(res);
    }

    return "(" + name + " * " + value + " + " + name + "c)";
  }


  std::string GlslWriter::signUniform(const std::string& sampler, const std::string& value) {
    if (!m_options.emulateSigned)
      return value;

    std::string name = sampler + "_sgn";

    if (m_declaredUniforms.insert(name).second) {
      m_decls << "uniform vec4 " << name << ";\n";
      m_decls << "uniform vec4 " << name << "c;\n";

      GlslResource res;
      res.slot = m_samplerSlots[sampler];
      res.kind = GlslResourceKind::TextureSign;
      res.name = name;
      m_result.resources.push_back(res);
    }

    return "(" + value + " * " + name + " + " + name + "c)";
  }


  std::string GlslWriter::sizeUniform(const std::string& sampler) {
    return textureUniform(sampler, "_size", "vec3", GlslResourceKind::TextureSize);
  }


  std::string GlslWriter::textureUniform(const std::string& sampler, const char* suffix,
      const char* type, GlslResourceKind kind) {
    std::string name = sampler + suffix;

    if (m_declaredUniforms.insert(name).second) {
      m_decls << "uniform " << type << " " << name << ";\n";

      GlslResource res;
      res.slot = m_samplerSlots[sampler];
      res.kind = kind;
      res.name = name;
      m_result.resources.push_back(res);
    }

    return name;
  }


  std::string GlslWriter::sample(const GlslSample& s) {
    uint32_t dims = s.target == GL_TEXTURE_2D ? 2 : 3;
    std::string coord = s.coord;

    if (s.shadow)
      coord = "vec" + std::to_string(dims + 1) + "(" + coord + ", " + s.reference + ")";

    if (legacy()) {
      std::string dim = s.target == GL_TEXTURE_3D ? "3D" : (s.target == GL_TEXTURE_CUBE_MAP ? "Cube" : "2D");

      // No cube map depth comparison in GLSL 1.20, compare the depth
      // the lookup returns against the reference instead
      if (s.shadow && s.target == GL_TEXTURE_CUBE_MAP) {
        GlslSample color = s;
        color.shadow = false;
        std::string depth = sample(color) + ".x";
        return "((" + s.reference + " <= " + depth + ") ? 1.0 : 0.0)";
      }

      std::string fn = (s.shadow ? "shadow" : "texture") + dim;
      std::string extra;

      switch (s.lod) {
        case GlslLod::Implicit:
          break;

        case GlslLod::Bias:
          extra = ", " + s.lodValue;
          break;

        case GlslLod::Explicit:
          fn += "Lod";
          extra = ", " + s.lodValue;
          break;

        case GlslLod::Grad:
          fn += "GradARB";
          extra = ", " + s.gradX + ", " + s.gradY;
          break;
      }

      std::string result = fn + "(" + s.sampler + ", " + coord + extra + ")";

      // Depth comparisons return the same value in every channel
      return s.shadow ? result + ".x" : swizzleUniform(s.sampler, result);
    }

    std::string fn;
    std::string extra;

    // No textureLod for shadow cubes. Zero gradients pick the
    // base level, which is what D3D comparisons at LOD 0 want.
    switch (s.lod) {
      case GlslLod::Implicit:
        fn = "texture";
        break;

      case GlslLod::Bias:
        fn = "texture";
        extra = ", " + s.lodValue;
        break;

      case GlslLod::Explicit:
        if (s.shadow && s.target == GL_TEXTURE_CUBE_MAP) {
          fn = "textureGrad";
          extra = ", vec3(0.0), vec3(0.0)";
        } else {
          fn = "textureLod";
          extra = ", " + s.lodValue;
        }
        break;

      case GlslLod::Grad:
        fn = "textureGrad";
        extra = ", " + s.gradX + ", " + s.gradY;
        break;
    }

    return fn + "(" + s.sampler + ", " + coord + extra + ")";
  }


  std::string GlslWriter::gather(const std::string& sampler, const std::string& coord) {
    if (!legacy() && require("GL_ARB_texture_gather"))
      return "textureGather(" + sampler + ", " + coord + ", 0)";

    // Read the four texels of the bilinear footprint at their centers
    // from the base level, in the order textureGather returns them
    std::string size = sizeUniform(sampler) + ".xy";
    std::string f = "floor(" + coord + " * " + size + " - 0.5)";
    std::string a = "((" + f + " + 0.5) / " + size + ")";
    std::string b = "((" + f + " + 1.5) / " + size + ")";

    auto texel = [&] (const std::string& u, const std::string& v) {
      return swizzleUniform(sampler, "texture2DLod(" + sampler + ", vec2(" + u + ", " + v + "), 0.0)") + ".x";
    };

    return "vec4(" + texel(a + ".x", b + ".y") + ", " + texel(b + ".x", b + ".y") + ", "
      + texel(b + ".x", a + ".y") + ", " + texel(a + ".x", a + ".y") + ")";
  }


  std::string GlslWriter::textureSize(const std::string& sampler, GLenum target) {
    if (legacy())
      return target == GL_TEXTURE_2D ? sizeUniform(sampler) + ".xy" : sizeUniform(sampler);

    return target == GL_TEXTURE_2D
      ? "vec2(textureSize(" + sampler + ", 0))"
      : "vec3(textureSize(" + sampler + ", 0))";
  }


  void GlslWriter::line(const std::string& text) {
    for (uint32_t i = 0; i < m_indent; i++)
      m_body << "  ";
    m_body << text << "\n";
  }


  void GlslWriter::legacyClipVertex(const std::string& position, uint32_t slot, uint32_t planeCount) {
    // GLSL 1.20 has no clip distances, clip the position through
    // gl_ClipVertex against GL clip planes holding the same planes,
    // which the state loads from the uniform buffer.
    line("gl_ClipVertex = " + position + ";");
    m_result.clipPlaneSlot = slot;
    m_result.clipPlaneCount = planeCount;
  }


  void GlslWriter::finish() {
    std::stringstream source;

    switch (m_options.dialect) {
      case GlslDialect::Glsl120:
        source << "#version 120\n";
        source << "#extension GL_ARB_shader_texture_lod : enable\n";
        break;

      case GlslDialect::Glsl330:
        source << "#version 330\n";
        break;

      case GlslDialect::Glsl430:
        source << "#version 430\n";
        break;
    }

    for (const auto& ext : m_extensions)
      source << "#extension " << ext << " : enable\n";

    if (m_result.pushVec4Count && m_result.pushUsesFloat)
      source << "uniform vec4 dxgl_pc_f[" << m_result.pushVec4Count << "];\n";

    if (m_result.pushVec4Count && m_result.pushUsesInt)
      source << "uniform ivec4 dxgl_pc_i[" << m_result.pushVec4Count << "];\n";

    for (const auto& res : m_result.resources) {
      if (res.kind == GlslResourceKind::UniformArray) {
        if (res.usesFloat)
          source << "uniform vec4 " << res.name << "_f[" << res.vec4Count << "];\n";
        if (res.usesInt)
          source << "uniform ivec4 " << res.name << "_i[" << res.vec4Count << "];\n";
      } else if (res.kind == GlslResourceKind::UniformBlock) {
        source << "layout(std140) uniform " << res.name << " {\n";
        source << "  vec4 m0[" << res.vec4Count << "];\n";
        source << "} dxgl_ubi" << res.slot << ";\n";
      }
    }

    bool posFixup = m_result.usesPosFixup && m_options.lastStage
      && (m_stage == GL_VERTEX_SHADER || m_stage == GL_GEOMETRY_SHADER || m_stage == GL_TESS_EVALUATION_SHADER);

    if (posFixup)
      source << "uniform vec4 dxgl_pos_fixup;\n";

    if (m_result.usesDrawParams)
      source << "uniform ivec4 dxgl_draw_params;\n";

    std::string decls = m_decls.str();
    markBindlessSamplers(decls);

    source << decls;
    source << "void main() {\n";
    source << m_body.str();

    if (m_stage == GL_FRAGMENT_SHADER && m_options.alphaToCoverage && !m_fragOut0.empty())
      source << "  if (" << m_fragOut0 << ".a < 0.5) discard;\n";

    if (posFixup && !m_manualPosFixup)
      source << positionFixupCode("  ");

    source << "}\n";
    m_result.source = source.str();
  }


  void GlslWriter::markBindlessSamplers(std::string& decls) {
    uint32_t units = 0;

    for (const auto& res : m_result.resources) {
      if (res.kind == GlslResourceKind::Sampler || res.kind == GlslResourceKind::TexelBuffer)
        units += 1;
    }

    m_result.samplerUnits = units;

    if (units <= m_options.maxSamplers || !m_options.bindlessTextures)
      return;

    // Buffer textures stay on units, GL does not let a texture
    // with a handle point at another buffer
    for (auto& res : m_result.resources) {
      if (res.kind != GlslResourceKind::Sampler)
        continue;

      res.bindless = true;
      units -= 1;

      for (const char* end : { ";", "[" }) {
        size_t pos = decls.find(" " + res.name + end);

        if (pos == std::string::npos)
          continue;

        size_t start = decls.rfind('\n', pos);
        start = start == std::string::npos ? 0 : start + 1;

        if (decls.compare(start, 8, "uniform ") == 0)
          decls.insert(start, "layout(bindless_sampler) ");

        break;
      }
    }

    m_result.samplerUnits = units;
    m_extensions.insert("GL_ARB_bindless_texture");
  }


  std::string GlslWriter::positionFixupCode(const std::string& indent) {
    std::string code = indent + "gl_Position.xy += dxgl_pos_fixup.xy * gl_Position.w;\n";

    if (!m_options.clipControl) {
      code += indent + "gl_Position.y = -gl_Position.y;\n";
      code += indent + "gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;\n";
    }

    if (m_stage == GL_GEOMETRY_SHADER)
      m_manualPosFixup = true;

    m_result.usesPosFixup = true;
    return code;
  }


  bool GlslWriter::gpuShader5() {
    if (m_options.dialect == GlslDialect::Glsl430)
      return true;

    if (legacy())
      return false;

    m_extensions.insert("GL_ARB_gpu_shader5");
    return true;
  }


  std::string GlslWriter::varyingInArray(uint32_t location) {
    bool defined = location < 32 && (m_options.definedInputs & (1u << location));

    if (!defined)
      return std::string();

    std::string name = m_options.inputPrefix + std::to_string(location);

    if (m_declaredVaryings.insert(location).second)
      m_decls << "in vec4 " << name << "[];\n";

    return name;
  }


  std::string GlslWriter::baseVertex() {
    // Vulkan gives the first vertex of non-indexed draws here, while
    // gl_BaseVertexARB is zero for them. The uniform holds the right
    // value for direct draws, indexed indirect draws use the builtin.
    m_result.usesDrawParams = true;

    if (m_options.drawParameters) {
      m_extensions.insert("GL_ARB_shader_draw_parameters");
      return "(dxgl_draw_params.y != 0 ? gl_BaseVertexARB : dxgl_draw_params.x)";
    }

    return "dxgl_draw_params.x";
  }


  std::string GlslWriter::dummyBuiltin(const std::string& what, const std::string& type) {
    // Builtins the driver lacks become plain variables, writes are dropped
    std::string name = "dxgl_unused_" + what;
    std::string base = type.substr(0, type.find('['));
    std::string suffix = type.find('[') != std::string::npos ? type.substr(type.find('[')) : "";

    if (m_declaredUniforms.insert(name).second)
      m_decls << base << " " << name << suffix << ";\n";

    return name;
  }


  std::string GlslWriter::layerViewport(bool layer, bool input) {
    bool core = input ? m_stage == GL_FRAGMENT_SHADER
                      : m_stage == GL_GEOMETRY_SHADER;

    if (!core) {
      if (!m_options.viewportLayerArray)
        return dummyBuiltin(layer ? "layer" : "viewport", "int");

      m_extensions.insert("GL_ARB_shader_viewport_layer_array");
    } else if (input) {
      require("GL_ARB_fragment_layer_viewport");
    }

    if (!layer)
      require("GL_ARB_viewport_array");

    return layer ? "gl_Layer" : "gl_ViewportIndex";
  }


  std::string GlslWriter::cullDistance(bool input, uint32_t count) {
    if (!m_options.cullDistance)
      return dummyBuiltin("cull", "float[8]");

    // Core only in GLSL 4.50, above every dialect the writer emits
    m_extensions.insert("GL_ARB_cull_distance");

    if (m_declaredUniforms.insert("gl_CullDistance").second)
      m_decls << (input ? "in" : "out") << " float gl_CullDistance[" << count << "];\n";

    return "gl_CullDistance";
  }


  std::string GlslWriter::stencilRef() {
    if (!m_options.stencilExport)
      return dummyBuiltin("stencil_ref", "int");

    m_extensions.insert("GL_ARB_shader_stencil_export");
    return "gl_FragStencilRefARB";
  }


  std::string GlslWriter::sampleMask(bool input) {
    if (input) {
      if (!gpuShader5())
        m_extensions.insert("GL_ARB_sample_shading");
      return "gl_SampleMaskIn";
    }

    require("GL_ARB_sample_shading");
    return "gl_SampleMask";
  }


  std::string GlslWriter::sampleId() {
    require("GL_ARB_sample_shading");
    return "gl_SampleID";
  }


  std::string GlslWriter::samplePosition() {
    require("GL_ARB_sample_shading");
    return "gl_SamplePosition";
  }


  std::string GlslWriter::helperInvocation() {
    return m_options.dialect == GlslDialect::Glsl430 ? "gl_HelperInvocation" : "false";
  }


  std::string GlslWriter::invocationId() {
    if (m_stage == GL_GEOMETRY_SHADER)
      require("GL_ARB_gpu_shader5");
    return "gl_InvocationID";
  }


  std::string GlslWriter::combinedSampler(uint32_t imageSlot, uint32_t samplerSlot,
      const std::string& type, GLenum target) {
    bool combined = samplerSlot != ~0u;
    bool shadow = type.find("Shadow") != std::string::npos;

    std::string name = "dxgl_t" + std::to_string(imageSlot) + "_"
      + (combined ? "s" + std::to_string(samplerSlot) : std::string())
      + (shadow ? "d" : "");

    if (!m_declaredUniforms.insert(name).second)
      return name;

    m_decls << "uniform " << type << " " << name << ";\n";
    m_samplerSlots[name] = imageSlot;

    GlslResource res;
    res.slot = imageSlot;
    res.samplerSlot = samplerSlot;
    res.kind = GlslResourceKind::Sampler;
    res.name = name;
    res.target = target;
    m_result.resources.push_back(res);
    return name;
  }


  std::string GlslWriter::imageResource(uint32_t slot, const std::string& qualifiers,
      const std::string& type, GlslResourceKind kind, GLenum target, bool range, bool buffer) {
    std::string name = "dxgl_r" + std::to_string(slot);

    if (!m_declaredUniforms.insert(name).second)
      return name;

    if (range)
      m_decls << "uniform ivec3 " << name << "_range;\n";

    m_decls << qualifiers << "uniform " << type << " " << name << ";\n";
    m_samplerSlots[name] = slot;

    GlslResource res;
    res.slot = slot;
    res.kind = kind;
    res.name = name;
    res.range = range;
    res.buffer = buffer;
    res.target = target;
    m_result.resources.push_back(res);
    return name;
  }


  std::string GlslWriter::storageUintRead(uint32_t slot, bool coherent, const std::string& index) {
    if (storageBuffers())
      return storageUint(slot, coherent, false, false) + "[" + index + "]";

    std::string i = "int(" + index + ")";
    return "uint(" + uniformArray(slot, m_options.maxUniformBlockSize / 16, true, i + " >> 2", true) + "[" + i + " & 3])";
  }


  std::string GlslWriter::storageUint(uint32_t slot, bool coherent, bool readonly, bool writeonly) {
    if (!storageBuffers())
      throw DxvkError("GlslWriter: Storage buffer writes need GL_ARB_shader_storage_buffer_object");

    std::string block = "dxgl_sb" + std::to_string(slot);
    std::string inst = "dxgl_sbi" + std::to_string(slot);

    // Buffers that are neither read nor written, as for size queries
    if (readonly && writeonly)
      readonly = writeonly = false;

    if (m_declaredUniforms.insert(block).second) {
      m_decls << "layout(std430) " << (coherent ? "coherent " : "")
              << (readonly ? "readonly " : "") << (writeonly ? "writeonly " : "")
              << "buffer " << block << " {\n  uint m0[];\n} " << inst << ";\n";

      GlslResource res;
      res.slot = slot;
      res.kind = GlslResourceKind::StorageBuffer;
      res.name = block;
      m_result.resources.push_back(res);
    }

    return inst + ".m0";
  }


  std::string GlslWriter::convertTexel(const std::string& value, const std::string& code, bool integer) {
    if (integer) {
      if (!std::exchange(m_texelHelperU, true))
        m_decls << glslTexelHelper(true);

      return "dxgl_texel_u(" + value + ", " + code + ")";
    }

    if (!std::exchange(m_texelHelper, true))
      m_decls << glslTexelHelper(false);

    return "dxgl_texel(" + value + ", " + code + ")";
  }


  std::string GlslWriter::derivative(const char* fn, bool fine, bool coarse) {
    if ((!fine && !coarse) || !m_options.derivativeControl)
      return fn;

    // Core only in GLSL 4.50, above every dialect the writer emits
    m_extensions.insert("GL_ARB_derivative_control");

    return std::string(fn) + (fine ? "Fine" : "Coarse");
  }


  const char* glslImageFormatQualifier(uint32_t unitFormat, int kind) {
    struct Entry { GLenum format; const char* name; int kind; };

    static const Entry s_entries[] = {
      { GL_RGBA32F, "rgba32f", 0 }, { GL_RGBA16F, "rgba16f", 0 }, { GL_RG32F, "rg32f", 0 },
      { GL_RG16F, "rg16f", 0 }, { GL_R11F_G11F_B10F, "r11f_g11f_b10f", 0 }, { GL_R32F, "r32f", 0 },
      { GL_R16F, "r16f", 0 }, { GL_RGBA16, "rgba16", 0 }, { GL_RGB10_A2, "rgb10_a2", 0 },
      { GL_RGBA8, "rgba8", 0 }, { GL_RG16, "rg16", 0 }, { GL_RG8, "rg8", 0 }, { GL_R16, "r16", 0 },
      { GL_R8, "r8", 0 }, { GL_RGBA16_SNORM, "rgba16_snorm", 0 }, { GL_RGBA8_SNORM, "rgba8_snorm", 0 },
      { GL_RG16_SNORM, "rg16_snorm", 0 }, { GL_RG8_SNORM, "rg8_snorm", 0 }, { GL_R16_SNORM, "r16_snorm", 0 },
      { GL_R8_SNORM, "r8_snorm", 0 },
      { GL_RGBA32I, "rgba32i", 1 }, { GL_RGBA16I, "rgba16i", 1 }, { GL_RGBA8I, "rgba8i", 1 },
      { GL_RG32I, "rg32i", 1 }, { GL_RG16I, "rg16i", 1 }, { GL_RG8I, "rg8i", 1 }, { GL_R32I, "r32i", 1 },
      { GL_R16I, "r16i", 1 }, { GL_R8I, "r8i", 1 },
      { GL_RGBA32UI, "rgba32ui", 2 }, { GL_RGBA16UI, "rgba16ui", 2 }, { GL_RGB10_A2UI, "rgb10_a2ui", 2 },
      { GL_RGBA8UI, "rgba8ui", 2 }, { GL_RG32UI, "rg32ui", 2 }, { GL_RG16UI, "rg16ui", 2 },
      { GL_RG8UI, "rg8ui", 2 }, { GL_R32UI, "r32ui", 2 }, { GL_R16UI, "r16ui", 2 }, { GL_R8UI, "r8ui", 2 },
    };

    for (const auto& e : s_entries) {
      if (e.format == unitFormat)
        return e.kind == kind ? e.name : nullptr;
    }

    return nullptr;
  }


  const char* glslTexelHelper(bool integer) {
    if (integer) {
      return "uvec4 dxgl_texel_u(uvec4 v, int c) {\n"
             "  if ((c & 15) != 6) return v;\n"
             "  uint w = v.x | (v.y << 8) | (v.z << 16) | (v.w << 24);\n"
             "  return uvec4(w, w >> 10, w >> 20, w >> 30) & uvec4(1023u, 1023u, 1023u, 3u);\n"
             "}\n";
    }

    return "float dxgl_ufloat(uint x, uint mbits) {\n"
           "  uint e = x >> mbits;\n"
           "  float m = float(x & ((1u << mbits) - 1u)) / float(1u << mbits);\n"
           "  if (e == 0u) return m * exp2(-14.0);\n"
           "  if (e == 31u) return uintBitsToFloat(m != 0.0 ? 0x7fc00000u : 0x7f800000u);\n"
           "  return exp2(float(e) - 15.0) * (1.0 + m);\n"
           "}\n"
           "vec4 dxgl_texel(vec4 v, int c) {\n"
           "  int n = c >> 4;\n"
           "  c &= 15;\n"
           "  if (c == 0) return v;\n"
           "  if (c == 3) return v.bgra;\n"
           "  if (c <= 2) {\n"
           "    float m = c == 1 ? 255.0 : 65535.0;\n"
           "    vec4 b = floor(v * m + 0.5);\n"
           "    b -= step(vec4(0.5 * m), b) * (m + 1.0);\n"
           "    return mix(v, max(b / floor(0.5 * m), vec4(-1.0)), lessThan(ivec4(0, 1, 2, 3), ivec4(n)));\n"
           "  }\n"
           "  uvec4 b = uvec4(v * 255.0 + 0.5);\n"
           "  uint w = b.x | (b.y << 8) | (b.z << 16) | (b.w << 24);\n"
           "  if (c == 4) return vec4(uvec4(w, w >> 10, w >> 20, w >> 30) & uvec4(1023u, 1023u, 1023u, 3u)) / vec4(1023.0, 1023.0, 1023.0, 3.0);\n"
           "  return vec4(dxgl_ufloat(w & 0x7ffu, 6u), dxgl_ufloat((w >> 11) & 0x7ffu, 6u), dxgl_ufloat(w >> 22, 5u), 1.0);\n"
           "}\n";
  }

}

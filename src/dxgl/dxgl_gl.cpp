#include <cstring>
#include <vector>

#include "../util/config/config.h"

#include "dxgl_include.h"

namespace dxvk::gl {

  void Functions::load(Mode forcedMode) {
    #define DXGL_LOAD_FN(type, fn) fn = reinterpret_cast<type>(getProc(#fn));
    DXGL_GL_FUNCTIONS(DXGL_LOAD_FN)
    #undef DXGL_LOAD_FN

    auto getString = [] (GLenum name) {
      auto str = reinterpret_cast<const char*>(::glGetString(name));
      return std::string(str ? str : "");
    };

    vendor   = getString(GL_VENDOR);
    renderer = getString(GL_RENDERER);
    version  = getString(GL_VERSION);

    const char* versionStr = version.c_str();
    versionMajor = uint32_t(std::strtoul(versionStr, const_cast<char**>(&versionStr), 10));

    if (*versionStr == '.')
      versionMinor = uint32_t(std::strtoul(versionStr + 1, nullptr, 10));

    loadExtensions();

    mode = pickMode(forcedMode);

    loadFeatures();
    loadLimits();

    if (wglQueryCurrentRendererIntegerWINE) {
      GLuint value = 0;

      if (wglQueryCurrentRendererIntegerWINE(WGL_RENDERER_VENDOR_ID_WINE, &value))
        pciVendorId = value;
      if (wglQueryCurrentRendererIntegerWINE(WGL_RENDERER_DEVICE_ID_WINE, &value))
        pciDeviceId = value;
      if (wglQueryCurrentRendererIntegerWINE(WGL_RENDERER_VIDEO_MEMORY_WINE, &value))
        videoMemoryMb = value;
    }
  }


  bool Functions::hasExtension(const char* name) const {
    return m_extensions.find(name) != m_extensions.end();
  }


  Mode Functions::parseMode(const std::string& value) {
    std::string name = Config::toLower(value);

    if (name == "legacy")
      return Mode::Legacy;

    if (name == "main")
      return Mode::Main;

    if (!name.empty() && name != "auto")
      Logger::warn(str::format("GL: Unknown mode '", value, "', using auto"));

    return Mode::None;
  }


  const char* Functions::modeName(Mode mode) {
    switch (mode) {
      case Mode::None:   return "none";
      case Mode::Legacy: return "Legacy";
      case Mode::Main:   return "Main";
    }

    return "unknown";
  }


  void* Functions::getProc(const char* name) const {
    static const std::array<const char*, 3> suffixes = { "", "ARB", "EXT" };

    for (const char* suffix : suffixes) {
      std::string fullName = std::string(name) + suffix;
      auto proc = reinterpret_cast<void*>(::wglGetProcAddress(fullName.c_str()));

      // Some drivers return small integers instead of null.
      auto value = reinterpret_cast<intptr_t>(proc);

      if (value != 0 && value != 1 && value != 2 && value != 3 && value != -1)
        return proc;
    }

    static HMODULE opengl32 = ::GetModuleHandleA("opengl32.dll");
    return reinterpret_cast<void*>(::GetProcAddress(opengl32, name));
  }


  void Functions::loadExtensions() {
    m_extensions.clear();

    if (glGetStringi && hasVersion(3, 0)) {
      GLint count = 0;
      ::glGetIntegerv(GL_NUM_EXTENSIONS, &count);

      for (GLint i = 0; i < count; i++) {
        auto ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, i));

        if (ext)
          m_extensions.insert(ext);
      }
    } else {
      auto list = reinterpret_cast<const char*>(::glGetString(GL_EXTENSIONS));
      std::string current;

      for (const char* p = list ? list : ""; ; p++) {
        if (*p == ' ' || *p == '\0') {
          if (!current.empty())
            m_extensions.insert(current);
          current.clear();

          if (*p == '\0')
            break;
        } else {
          current += *p;
        }
      }
    }
  }


  Mode Functions::pickMode(Mode forcedMode) const {
    bool supportsMain = hasVersion(3, 3);

    bool supportsLegacy = hasVersion(2, 1)
      && (hasExtension("GL_ARB_framebuffer_object") || hasExtension("GL_EXT_framebuffer_object") || hasVersion(3, 0))
      && (hasExtension("GL_ARB_shader_texture_lod") || hasVersion(3, 0));

    // A forced mode does not fall back either.
    if (forcedMode == Mode::Main)
      return supportsMain ? Mode::Main : Mode::None;

    if (forcedMode == Mode::Legacy)
      return supportsLegacy ? Mode::Legacy : Mode::None;

    if (supportsMain)
      return Mode::Main;

    if (supportsLegacy)
      return Mode::Legacy;

    return Mode::None;
  }


  void Functions::loadFeatures() {
    bool main = mode == Mode::Main;

    // Hide 3.x core features in Legacy mode so it behaves
    // like a real GL 2.1 driver.
    auto has = [this, main] (const char* ext, uint32_t major, uint32_t minor) {
      return (main && hasVersion(major, minor)) || hasExtension(ext);
    };

    features.bufferStorage          = has("GL_ARB_buffer_storage", 4, 4) && glBufferStorage && glMapBufferRange;
    features.clipControl            = main && has("GL_ARB_clip_control", 4, 5) && glClipControl;
    features.computeShader          = main && has("GL_ARB_compute_shader", 4, 3)
                                   && has("GL_ARB_shader_image_load_store", 4, 2) && glDispatchCompute;
    features.sync                   = has("GL_ARB_sync", 3, 2) && glFenceSync;
    features.timerQuery             = has("GL_ARB_timer_query", 3, 3) && glQueryCounter;
    features.baseVertex             = has("GL_ARB_draw_elements_base_vertex", 3, 2) && glDrawElementsBaseVertex;
    features.instancedArrays        = has("GL_ARB_instanced_arrays", 3, 3) && glVertexAttribDivisor;
    features.drawInstanced          = has("GL_ARB_draw_instanced", 3, 1) && glDrawArraysInstanced;
    features.textureFloat           = has("GL_ARB_texture_float", 3, 0);
    features.textureRg              = has("GL_ARB_texture_rg", 3, 0);
    features.textureSnorm           = has("GL_EXT_texture_snorm", 3, 1);
    features.textureSwizzle         = has("GL_ARB_texture_swizzle", 3, 3) || hasExtension("GL_EXT_texture_swizzle");
    features.textureCompressionS3tc = hasExtension("GL_EXT_texture_compression_s3tc");
    features.textureCompressionRgtc = has("GL_ARB_texture_compression_rgtc", 3, 0);
    features.textureSrgbDecode      = hasExtension("GL_EXT_texture_sRGB_decode");
    features.pipelineStatistics     = main && has("GL_ARB_pipeline_statistics_query", 4, 6);
    features.textureBarrier         = (has("GL_ARB_texture_barrier", 4, 5) || hasExtension("GL_NV_texture_barrier")) && glTextureBarrier;
    features.depthClamp             = has("GL_ARB_depth_clamp", 3, 2);
    features.seamlessCubeMap        = has("GL_ARB_seamless_cube_map", 3, 2);
    features.seamlessCubeMapPerTexture = hasExtension("GL_ARB_seamless_cubemap_per_texture")
                                    || hasExtension("GL_AMD_seamless_cubemap_per_texture");
    features.demoteToHelperInvocation = main && hasExtension("GL_EXT_demote_to_helper_invocation");
    features.anisotropicFilter      = has("GL_ARB_texture_filter_anisotropic", 4, 6) || hasExtension("GL_EXT_texture_filter_anisotropic");
    features.polygonOffsetClamp     = (has("GL_ARB_polygon_offset_clamp", 4, 6) || hasExtension("GL_EXT_polygon_offset_clamp")) && glPolygonOffsetClampEXT;
    features.copyImage              = main && has("GL_ARB_copy_image", 4, 3) && glCopyImageSubData;
    features.programBinary          = has("GL_ARB_get_program_binary", 4, 1) && glProgramBinary;
    features.parallelShaderCompile  = (hasExtension("GL_KHR_parallel_shader_compile") || hasExtension("GL_ARB_parallel_shader_compile")) && glMaxShaderCompilerThreadsKHR;
    features.drawBuffersBlend       = has("GL_ARB_draw_buffers_blend", 4, 0)
      && glBlendFuncSeparatei && glBlendEquationSeparatei && glEnablei && glDisablei;
    features.dualSourceBlend        = has("GL_ARB_blend_func_extended", 3, 3) && glBindFragDataLocationIndexed;
    features.framebufferSrgb        = has("GL_ARB_framebuffer_sRGB", 3, 0) || hasExtension("GL_EXT_framebuffer_sRGB");
    features.framebufferMultisample = has("GL_ARB_framebuffer_object", 3, 0) || hasExtension("GL_EXT_framebuffer_multisample");
    features.textureMultisample     = main && glTexImage2DMultisample;
    features.depthBufferFloat       = has("GL_ARB_depth_buffer_float", 3, 0);
    features.packedDepthStencil     = has("GL_ARB_framebuffer_object", 3, 0) || hasExtension("GL_EXT_packed_depth_stencil");
    // The EXT entry point has the same signature and enum values
    features.provokingVertex        = (has("GL_ARB_provoking_vertex", 3, 2) || hasExtension("GL_EXT_provoking_vertex"))
                                   && glProvokingVertex;
    features.gpuShader4             = hasExtension("GL_EXT_gpu_shader4");
    features.debugOutput            = (has("GL_KHR_debug", 4, 3) || hasExtension("GL_ARB_debug_output")) && glDebugMessageCallback;

    // Only used by D3D10 and up, which need Main mode anyway
    features.geometryShader         = main && hasVersion(3, 2);
    features.transformFeedback      = main && glTransformFeedbackVaryings && glBeginTransformFeedback;
    features.transformFeedback2     = main && has("GL_ARB_transform_feedback2", 4, 0)
                                   && glPauseTransformFeedback && glResumeTransformFeedback;
    features.transformFeedback3     = main && has("GL_ARB_transform_feedback3", 4, 0) && glBeginQueryIndexed
                                   && has("GL_ARB_transform_feedback2", 4, 0) && glDrawTransformFeedback;
    features.conditionalRender      = main && glBeginConditionalRender;
    features.viewportArray          = main && has("GL_ARB_viewport_array", 4, 1) && glViewportIndexedf;
    features.cubeMapArray           = main && has("GL_ARB_texture_cube_map_array", 4, 0);
    features.sampleShading          = main && has("GL_ARB_sample_shading", 4, 0) && glMinSampleShading;
    features.textureGather          = main && has("GL_ARB_texture_gather", 4, 0);
    features.gpuShader5             = main && hasVersion(4, 0);
    features.tessellation           = main && has("GL_ARB_tessellation_shader", 4, 0) && glPatchParameteri;
    features.drawIndirect           = main && has("GL_ARB_draw_indirect", 4, 0) && glDrawArraysIndirect;
    features.multiDrawIndirect      = main && has("GL_ARB_multi_draw_indirect", 4, 3) && glMultiDrawArraysIndirect;
    features.indirectParameters     = main && has("GL_ARB_indirect_parameters", 4, 6) && glMultiDrawArraysIndirectCount;
    features.baseInstance           = main && has("GL_ARB_base_instance", 4, 2) && glDrawArraysInstancedBaseInstance;
    features.imageLoadStore         = main && has("GL_ARB_shader_image_load_store", 4, 2) && glBindImageTexture;
    features.storageBuffer          = main && has("GL_ARB_shader_storage_buffer_object", 4, 3);
    features.clearBufferObject      = main && has("GL_ARB_clear_buffer_object", 4, 3) && glClearBufferSubData;
    features.textureBufferRange     = main && has("GL_ARB_texture_buffer_range", 4, 3) && glTexBufferRange;
    features.textureCompressionBptc = main && has("GL_ARB_texture_compression_bptc", 4, 2);
    features.textureSrgbR8          = hasExtension("GL_EXT_texture_sRGB_R8");
    features.textureSrgbRG8         = hasExtension("GL_EXT_texture_sRGB_RG8");
    features.vertexType10f11f11f    = main && has("GL_ARB_vertex_type_10f_11f_11f_rev", 4, 4);
    features.cullDistance           = main && has("GL_ARB_cull_distance", 4, 5);
    features.stencilExport          = main && hasExtension("GL_ARB_shader_stencil_export");
    features.viewportLayerArray     = main && (hasExtension("GL_ARB_shader_viewport_layer_array") || hasExtension("GL_AMD_vertex_shader_layer"));
    features.derivativeControl      = main && has("GL_ARB_derivative_control", 4, 5);
    // Views need immutable storage, and the compatibility class query
    features.textureView            = main && has("GL_ARB_texture_view", 4, 3) && has("GL_ARB_texture_storage", 4, 2)
                                   && has("GL_ARB_internalformat_query2", 4, 3)
                                   && glTexStorage2D && glTexStorage3D && glTextureView && glGetInternalformativ;
    features.textureStorageMultisample = features.textureView && has("GL_ARB_texture_storage_multisample", 4, 3)
                                   && glTexStorage2DMultisample && glTexStorage3DMultisample;
    features.stencilTexturing       = main && has("GL_ARB_stencil_texturing", 4, 3);
    features.bindlessTexture        = main && hasVersion(4, 3) && hasExtension("GL_ARB_bindless_texture")
                                   && glGetTextureHandleARB && glGetTextureSamplerHandleARB
                                   && glMakeTextureHandleResidentARB && glMakeTextureHandleNonResidentARB
                                   && glUniformHandleui64ARB && features.textureView;
    features.mirrorClampToEdge      = has("GL_ARB_texture_mirror_clamp_to_edge", 4, 4)
                                   || hasExtension("GL_EXT_texture_mirror_clamp")
                                   || hasExtension("GL_ATI_texture_mirror_once");

    // Adaptive vsync, needed for fifo_relaxed
    const char* wglExtensions = wglGetExtensionsStringARB
      ? wglGetExtensionsStringARB(::wglGetCurrentDC()) : nullptr;
    features.swapControlTear        = wglSwapIntervalEXT && wglExtensions
                                   && std::strstr(wglExtensions, "WGL_EXT_swap_control_tear");
  }


  uint32_t Functions::d3dFeatureLevel() const {
    if (mode != Mode::Main || !features.geometryShader || !features.transformFeedback)
      return 0;

    // Everything feature level 11 needs is core in GL 4.3
    bool fl11 = features.tessellation && features.computeShader && features.imageLoadStore
             && features.storageBuffer && features.drawIndirect && features.textureCompressionBptc
             && features.cubeMapArray && features.sampleShading && features.textureGather;

    // 11_1 wants 64 UAV slots in every stage, more than GL drivers give
    if (fl11)
      return 0xb000;

    if (features.cubeMapArray && features.sampleShading && features.textureGather)
      return 0xa100;

    return 0xa000;
  }


  void Functions::loadLimits() {
    ::glGetIntegerv(GL_MAX_TEXTURE_SIZE,                 &maxTextureSize);
    ::glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE,              &max3DTextureSize);
    ::glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE,        &maxCubeMapSize);

    // Array and buffer textures are core in GL 3.1, Legacy mode has neither
    if (mode == Mode::Main) {
      ::glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS,       &maxArrayLayers);
      ::glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE,        &maxTexelBufferSize);
    }
    ::glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &maxTextureUnits);
    ::glGetIntegerv(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS,   &stageTextureUnits[0]);
    ::glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS,          &stageTextureUnits[1]);

    if (features.computeShader)
      ::glGetIntegerv(GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS, &stageTextureUnits[2]);

    if (features.geometryShader)
      ::glGetIntegerv(GL_MAX_GEOMETRY_TEXTURE_IMAGE_UNITS, &stageTextureUnits[3]);

    if (features.tessellation) {
      ::glGetIntegerv(GL_MAX_TESS_CONTROL_TEXTURE_IMAGE_UNITS,    &stageTextureUnits[4]);
      ::glGetIntegerv(GL_MAX_TESS_EVALUATION_TEXTURE_IMAGE_UNITS, &stageTextureUnits[5]);
    }
    ::glGetIntegerv(GL_MAX_VERTEX_ATTRIBS,               &maxVertexAttribs);
    ::glGetIntegerv(GL_MAX_CLIP_PLANES,                  &maxClipPlanes);
    ::glGetIntegerv(GL_MAX_DRAW_BUFFERS,                 &maxDrawBuffers);
    ::glGetIntegerv(GL_MAX_VERTEX_UNIFORM_COMPONENTS,    &maxVertexUniforms);
    ::glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS,  &maxFragmentUniforms);

    if (features.framebufferMultisample)
      ::glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);

    // GL may round a sample count up to one it supports, so only report
    // counts that every common format supports exactly. The per format
    // list needs ARB_internalformat_query (GL 4.2), else trust the limit.
    sampleCountMask = 1u;

    for (int32_t i = 2; i <= maxSamples && i <= 8; i *= 2)
      sampleCountMask |= uint32_t(i);

    // Core GL does not require signed normalized targets (GL 4.6 table
    // 8.12), ask the driver, ARB_internalformat_query2
    if (features.textureSnorm && glGetInternalformativ && (hasVersion(4, 3) || hasExtension("GL_ARB_internalformat_query2"))) {
      const GLenum formats[] = { GL_R8_SNORM, GL_RG8_SNORM, GL_RGBA8_SNORM, GL_R16_SNORM, GL_RG16_SNORM, GL_RGBA16_SNORM };

      features.renderSnorm = true;
      features.blendSnorm = true;

      for (GLenum format : formats) {
        GLint renderable = GL_NONE;
        GLint blend = GL_NONE;
        glGetInternalformativ(GL_TEXTURE_2D, format, GL_FRAMEBUFFER_RENDERABLE, 1, &renderable);
        glGetInternalformativ(GL_TEXTURE_2D, format, GL_FRAMEBUFFER_BLEND, 1, &blend);

        features.renderSnorm &= renderable == GL_FULL_SUPPORT;
        features.blendSnorm &= blend == GL_FULL_SUPPORT;
      }

      features.blendSnorm &= features.renderSnorm;
    }

    if (features.framebufferMultisample && glGetInternalformativ && (hasVersion(4, 2) || hasExtension("GL_ARB_internalformat_query"))) {
      const GLenum target = features.textureMultisample ? GL_TEXTURE_2D_MULTISAMPLE : GL_RENDERBUFFER;
      const GLenum formats[] = { GL_RGBA8, GL_SRGB8_ALPHA8, GL_RGBA16F, GL_DEPTH24_STENCIL8, GL_DEPTH_COMPONENT32F };

      for (GLenum format : formats) {
        GLint count = 0;
        glGetInternalformativ(target, format, GL_NUM_SAMPLE_COUNTS, 1, &count);

        std::vector<GLint> counts(size_t(std::max(count, 0)));

        if (count > 0)
          glGetInternalformativ(target, format, GL_SAMPLES, count, counts.data());

        uint32_t mask = 1u;

        for (GLint c : counts) {
          if (c >= 2 && c <= 64 && !(c & (c - 1)))
            mask |= uint32_t(c);
        }

        sampleCountMask &= mask;
      }
    }

    if (mode == Mode::Main) {
      ::glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE,           &maxUniformBlockSize);
      ::glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT,  &uboAlignment);
      ::glGetIntegerv(GL_MAX_CLIP_DISTANCES,               &maxClipDistances);
    }

    if (features.geometryShader)
      ::glGetIntegerv(GL_MAX_GEOMETRY_OUTPUT_VERTICES, &maxGeometryOutputVertices);

    if (features.transformFeedback) {
      ::glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS, &maxXfbComponents);
      maxXfbBuffers = 1;

      if (features.transformFeedback3)
        ::glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_BUFFERS, &maxXfbBuffers);
      else
        ::glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS, &maxXfbBuffers);
    }

    if (features.viewportArray)
      ::glGetIntegerv(GL_MAX_VIEWPORTS, &maxViewports);

    if (features.tessellation)
      ::glGetIntegerv(GL_MAX_TESS_GEN_LEVEL, &maxTessGenLevel);

    if (features.imageLoadStore)
      ::glGetIntegerv(GL_MAX_IMAGE_UNITS, &maxImageUnits);

    if (features.storageBuffer) {
      ::glGetIntegerv(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, &maxStorageBufferBindings);
      ::glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &ssboAlignment);
    }

    if (features.textureBufferRange)
      ::glGetIntegerv(GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT, &tboAlignment);

    if (features.computeShader) {
      ::glGetIntegerv(GL_MAX_COMPUTE_SHARED_MEMORY_SIZE, &maxComputeSharedMemory);
      ::glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, &maxComputeInvocations);

      for (uint32_t i = 0; i < 3; i++) {
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_SIZE, i, &maxComputeWorkGroupSize[i]);
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT, i, &maxComputeWorkGroupCount[i]);
      }
    }

    if (features.anisotropicFilter)
      ::glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxAnisotropy);

    ::glGetFloatv(GL_MAX_TEXTURE_LOD_BIAS, &maxLodBias);
    ::glGetIntegerv(GL_SUBPIXEL_BITS, &subpixelBits);

    if (mode == Mode::Main) {
      ::glGetFloatv(GL_POINT_SIZE_RANGE, pointSizeRange);
      ::glGetFloatv(GL_POINT_SIZE_GRANULARITY, &pointSizeGranularity);
      ::glGetIntegerv(GL_MIN_PROGRAM_TEXEL_OFFSET, &texelOffset[0]);
      ::glGetIntegerv(GL_MAX_PROGRAM_TEXEL_OFFSET, &texelOffset[1]);
      ::glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &maxStageTextureUnits);
      ::glGetIntegerv(GL_MAX_VERTEX_UNIFORM_BLOCKS, &maxStageUniformBlocks);
      ::glGetIntegerv(GL_MAX_COMBINED_UNIFORM_BLOCKS, &maxCombinedUniformBlocks);
      ::glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &maxUniformBufferBindings);
      ::glGetIntegerv(GL_MAX_VERTEX_OUTPUT_COMPONENTS, &maxVertexOutputs);
      ::glGetIntegerv(GL_MAX_FRAGMENT_INPUT_COMPONENTS, &maxFragmentInputs);
      ::glGetIntegerv(GL_MAX_INTEGER_SAMPLES, &maxIntegerSamples);
      ::glGetIntegerv(GL_MAX_SAMPLE_MASK_WORDS, &maxSampleMaskWords);

      GLint fragmentBlocks = 0;
      ::glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_BLOCKS, &fragmentBlocks);
      maxStageUniformBlocks = std::min(maxStageUniformBlocks, fragmentBlocks);
    }

    if (features.dualSourceBlend)
      ::glGetIntegerv(GL_MAX_DUAL_SOURCE_DRAW_BUFFERS, &maxDualSourceBuffers);

    if (features.gpuShader5) {
      ::glGetIntegerv(GL_MIN_PROGRAM_TEXTURE_GATHER_OFFSET, &gatherOffset[0]);
      ::glGetIntegerv(GL_MAX_PROGRAM_TEXTURE_GATHER_OFFSET, &gatherOffset[1]);
      ::glGetFloatv(GL_MIN_FRAGMENT_INTERPOLATION_OFFSET, &interpolationOffset[0]);
      ::glGetFloatv(GL_MAX_FRAGMENT_INTERPOLATION_OFFSET, &interpolationOffset[1]);
      ::glGetIntegerv(GL_FRAGMENT_INTERPOLATION_OFFSET_BITS, &interpolationOffsetBits);
    }

    if (features.geometryShader) {
      ::glGetIntegerv(GL_MAX_GEOMETRY_INPUT_COMPONENTS, &maxGeometryInputs);
      ::glGetIntegerv(GL_MAX_GEOMETRY_OUTPUT_COMPONENTS, &maxGeometryOutputs);
      ::glGetIntegerv(GL_MAX_GEOMETRY_TOTAL_OUTPUT_COMPONENTS, &maxGeometryTotalOutputs);

      if (features.gpuShader5)
        ::glGetIntegerv(GL_MAX_GEOMETRY_SHADER_INVOCATIONS, &maxGeometryInvocations);
    }

    if (features.tessellation) {
      ::glGetIntegerv(GL_MAX_PATCH_VERTICES, &maxPatchVertices);
      ::glGetIntegerv(GL_MAX_TESS_CONTROL_INPUT_COMPONENTS, &maxTessControlInputs);
      ::glGetIntegerv(GL_MAX_TESS_CONTROL_OUTPUT_COMPONENTS, &maxTessControlOutputs);
      ::glGetIntegerv(GL_MAX_TESS_PATCH_COMPONENTS, &maxTessPatchOutputs);
      ::glGetIntegerv(GL_MAX_TESS_CONTROL_TOTAL_OUTPUT_COMPONENTS, &maxTessControlTotalOutputs);
      ::glGetIntegerv(GL_MAX_TESS_EVALUATION_INPUT_COMPONENTS, &maxTessEvalInputs);
      ::glGetIntegerv(GL_MAX_TESS_EVALUATION_OUTPUT_COMPONENTS, &maxTessEvalOutputs);
    }

    if (features.cullDistance) {
      ::glGetIntegerv(GL_MAX_CULL_DISTANCES, &maxCullDistances);
      ::glGetIntegerv(GL_MAX_COMBINED_CLIP_AND_CULL_DISTANCES, &maxCombinedClipCull);
    }

    if (features.storageBuffer) {
      GLint vertexBlocks = 0;
      ::glGetIntegerv(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, &vertexBlocks);
      ::glGetIntegerv(GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS, &maxStageStorageBlocks);
      maxStageStorageBlocks = std::min(maxStageStorageBlocks, vertexBlocks);

      if (glGetInteger64v)
        glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &maxStorageBlockSize);
    }

    if (features.imageLoadStore) {
      GLint vertexImages = 0;
      ::glGetIntegerv(GL_MAX_VERTEX_IMAGE_UNIFORMS, &vertexImages);
      ::glGetIntegerv(GL_MAX_FRAGMENT_IMAGE_UNIFORMS, &maxStageImageUniforms);
      maxStageImageUniforms = std::min(maxStageImageUniforms, vertexImages);
    }

    if (glGetInteger64v && hasVersion(4, 3))
      glGetInteger64v(GL_MAX_ELEMENT_INDEX, &maxElementIndex);

    // Clear errors left behind by queries the driver does not know.
    while (::glGetError() != GL_NO_ERROR)
      continue;
  }

}

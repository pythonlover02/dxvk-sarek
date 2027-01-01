#pragma once

#include <string>
#include <unordered_set>

namespace dxvk::gl {

  #ifndef WGL_RENDERER_VENDOR_ID_WINE
  #define WGL_RENDERER_VENDOR_ID_WINE               0x8183
  #define WGL_RENDERER_DEVICE_ID_WINE               0x8184
  #define WGL_RENDERER_VIDEO_MEMORY_WINE            0x8187
  #endif

  typedef BOOL (WINAPI * PFNWGLQUERYCURRENTRENDERERINTEGERWINEPROC) (GLenum attribute, GLuint* value);

  /**
   * \brief GL entry points
   */
  #define DXGL_GL_FUNCTIONS(X) \
    X(PFNGLGENBUFFERSPROC,                     glGenBuffers) \
    X(PFNGLDELETEBUFFERSPROC,                  glDeleteBuffers) \
    X(PFNGLBINDBUFFERPROC,                     glBindBuffer) \
    X(PFNGLBUFFERDATAPROC,                     glBufferData) \
    X(PFNGLBUFFERSUBDATAPROC,                  glBufferSubData) \
    X(PFNGLGETBUFFERSUBDATAPROC,               glGetBufferSubData) \
    X(PFNGLMAPBUFFERPROC,                      glMapBuffer) \
    X(PFNGLMAPBUFFERRANGEPROC,                 glMapBufferRange) \
    X(PFNGLFLUSHMAPPEDBUFFERRANGEPROC,         glFlushMappedBufferRange) \
    X(PFNGLUNMAPBUFFERPROC,                    glUnmapBuffer) \
    X(PFNGLBUFFERSTORAGEPROC,                  glBufferStorage) \
    X(PFNGLCOPYBUFFERSUBDATAPROC,              glCopyBufferSubData) \
    X(PFNGLBINDBUFFERRANGEPROC,                glBindBufferRange) \
    X(PFNGLBINDBUFFERBASEPROC,                 glBindBufferBase) \
    X(PFNGLACTIVETEXTUREPROC,                  glActiveTexture) \
    X(PFNGLTEXIMAGE3DPROC,                     glTexImage3D) \
    X(PFNGLTEXSUBIMAGE3DPROC,                  glTexSubImage3D) \
    X(PFNGLCOMPRESSEDTEXIMAGE2DPROC,           glCompressedTexImage2D) \
    X(PFNGLCOMPRESSEDTEXSUBIMAGE2DPROC,        glCompressedTexSubImage2D) \
    X(PFNGLCOMPRESSEDTEXIMAGE3DPROC,           glCompressedTexImage3D) \
    X(PFNGLCOMPRESSEDTEXSUBIMAGE3DPROC,        glCompressedTexSubImage3D) \
    X(PFNGLGETCOMPRESSEDTEXIMAGEPROC,          glGetCompressedTexImage) \
    X(PFNGLGENERATEMIPMAPPROC,                 glGenerateMipmap) \
    X(PFNGLTEXIMAGE2DMULTISAMPLEPROC,          glTexImage2DMultisample) \
    X(PFNGLCOPYIMAGESUBDATAPROC,               glCopyImageSubData) \
    X(PFNGLTEXBUFFERPROC,                      glTexBuffer) \
    X(PFNGLGENSAMPLERSPROC,                    glGenSamplers) \
    X(PFNGLDELETESAMPLERSPROC,                 glDeleteSamplers) \
    X(PFNGLBINDSAMPLERPROC,                    glBindSampler) \
    X(PFNGLSAMPLERPARAMETERIPROC,              glSamplerParameteri) \
    X(PFNGLSAMPLERPARAMETERFPROC,              glSamplerParameterf) \
    X(PFNGLSAMPLERPARAMETERFVPROC,             glSamplerParameterfv) \
    X(PFNGLGENFRAMEBUFFERSPROC,                glGenFramebuffers) \
    X(PFNGLDELETEFRAMEBUFFERSPROC,             glDeleteFramebuffers) \
    X(PFNGLBINDFRAMEBUFFERPROC,                glBindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC,           glFramebufferTexture2D) \
    X(PFNGLFRAMEBUFFERTEXTURE3DPROC,           glFramebufferTexture3D) \
    X(PFNGLFRAMEBUFFERTEXTURELAYERPROC,        glFramebufferTextureLayer) \
    X(PFNGLFRAMEBUFFERTEXTUREPROC,             glFramebufferTexture) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC,        glFramebufferRenderbuffer) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC,         glCheckFramebufferStatus) \
    X(PFNGLBLITFRAMEBUFFERPROC,                glBlitFramebuffer) \
    X(PFNGLDRAWBUFFERSPROC,                    glDrawBuffers) \
    X(PFNGLGENRENDERBUFFERSPROC,               glGenRenderbuffers) \
    X(PFNGLDELETERENDERBUFFERSPROC,            glDeleteRenderbuffers) \
    X(PFNGLBINDRENDERBUFFERPROC,               glBindRenderbuffer) \
    X(PFNGLRENDERBUFFERSTORAGEPROC,            glRenderbufferStorage) \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample) \
    X(PFNGLCLEARBUFFERFVPROC,                  glClearBufferfv) \
    X(PFNGLCLEARBUFFERIVPROC,                  glClearBufferiv) \
    X(PFNGLCLEARBUFFERUIVPROC,                 glClearBufferuiv) \
    X(PFNGLCLEARBUFFERFIPROC,                  glClearBufferfi) \
    X(PFNGLCREATESHADERPROC,                   glCreateShader) \
    X(PFNGLSHADERSOURCEPROC,                   glShaderSource) \
    X(PFNGLCOMPILESHADERPROC,                  glCompileShader) \
    X(PFNGLGETSHADERIVPROC,                    glGetShaderiv) \
    X(PFNGLGETSHADERINFOLOGPROC,               glGetShaderInfoLog) \
    X(PFNGLDELETESHADERPROC,                   glDeleteShader) \
    X(PFNGLCREATEPROGRAMPROC,                  glCreateProgram) \
    X(PFNGLATTACHSHADERPROC,                   glAttachShader) \
    X(PFNGLDETACHSHADERPROC,                   glDetachShader) \
    X(PFNGLLINKPROGRAMPROC,                    glLinkProgram) \
    X(PFNGLGETPROGRAMIVPROC,                   glGetProgramiv) \
    X(PFNGLGETPROGRAMINFOLOGPROC,              glGetProgramInfoLog) \
    X(PFNGLUSEPROGRAMPROC,                     glUseProgram) \
    X(PFNGLDELETEPROGRAMPROC,                  glDeleteProgram) \
    X(PFNGLGETUNIFORMLOCATIONPROC,             glGetUniformLocation) \
    X(PFNGLUNIFORM1IPROC,                      glUniform1i) \
    X(PFNGLUNIFORM2IPROC,                      glUniform2i) \
    X(PFNGLUNIFORM3IPROC,                      glUniform3i) \
    X(PFNGLUNIFORM1FPROC,                      glUniform1f) \
    X(PFNGLUNIFORM2FPROC,                      glUniform2f) \
    X(PFNGLUNIFORM3FVPROC,                     glUniform3fv) \
    X(PFNGLUNIFORM4FVPROC,                     glUniform4fv) \
    X(PFNGLUNIFORMMATRIX4FVPROC,               glUniformMatrix4fv) \
    X(PFNGLPOINTPARAMETERIPROC,                glPointParameteri) \
    X(PFNGLPRIMITIVERESTARTINDEXPROC,          glPrimitiveRestartIndex) \
    X(PFNGLFRAMEBUFFERPARAMETERIPROC,          glFramebufferParameteri) \
    X(PFNGLUNIFORM4IVPROC,                     glUniform4iv) \
    X(PFNGLGETUNIFORMBLOCKINDEXPROC,           glGetUniformBlockIndex) \
    X(PFNGLUNIFORMBLOCKBINDINGPROC,            glUniformBlockBinding) \
    X(PFNGLBINDATTRIBLOCATIONPROC,             glBindAttribLocation) \
    X(PFNGLBINDFRAGDATALOCATIONPROC,           glBindFragDataLocation) \
    X(PFNGLBINDFRAGDATALOCATIONINDEXEDPROC,    glBindFragDataLocationIndexed) \
    X(PFNGLPROGRAMBINARYPROC,                  glProgramBinary) \
    X(PFNGLGETPROGRAMBINARYPROC,               glGetProgramBinary) \
    X(PFNGLPROGRAMPARAMETERIPROC,              glProgramParameteri) \
    X(PFNGLDISPATCHCOMPUTEPROC,                glDispatchCompute) \
    X(PFNGLMEMORYBARRIERPROC,                  glMemoryBarrier) \
    X(PFNGLBINDIMAGETEXTUREPROC,               glBindImageTexture) \
    X(PFNGLMAXSHADERCOMPILERTHREADSKHRPROC,    glMaxShaderCompilerThreadsKHR) \
    X(PFNGLGENVERTEXARRAYSPROC,                glGenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC,                glBindVertexArray) \
    X(PFNGLDELETEVERTEXARRAYSPROC,             glDeleteVertexArrays) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC,        glEnableVertexAttribArray) \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC,       glDisableVertexAttribArray) \
    X(PFNGLVERTEXATTRIBPOINTERPROC,            glVertexAttribPointer) \
    X(PFNGLVERTEXATTRIBIPOINTERPROC,           glVertexAttribIPointer) \
    X(PFNGLVERTEXATTRIBDIVISORPROC,            glVertexAttribDivisor) \
    X(PFNGLVERTEXATTRIB4FPROC,                 glVertexAttrib4f) \
    X(PFNGLVERTEXATTRIBI4IPROC,                glVertexAttribI4i) \
    X(PFNGLVERTEXATTRIBI4UIPROC,               glVertexAttribI4ui) \
    X(PFNGLDRAWARRAYSINSTANCEDPROC,            glDrawArraysInstanced) \
    X(PFNGLDRAWELEMENTSINSTANCEDPROC,          glDrawElementsInstanced) \
    X(PFNGLDRAWELEMENTSBASEVERTEXPROC,         glDrawElementsBaseVertex) \
    X(PFNGLDRAWELEMENTSINSTANCEDBASEVERTEXPROC, glDrawElementsInstancedBaseVertex) \
    X(PFNGLBLENDFUNCSEPARATEPROC,              glBlendFuncSeparate) \
    X(PFNGLBLENDEQUATIONSEPARATEPROC,          glBlendEquationSeparate) \
    X(PFNGLBLENDFUNCSEPARATEIPROC,             glBlendFuncSeparatei) \
    X(PFNGLBLENDEQUATIONSEPARATEIPROC,         glBlendEquationSeparatei) \
    X(PFNGLBLENDCOLORPROC,                     glBlendColor) \
    X(PFNGLCOLORMASKIPROC,                     glColorMaski) \
    X(PFNGLENABLEIPROC,                        glEnablei) \
    X(PFNGLDISABLEIPROC,                       glDisablei) \
    X(PFNGLSTENCILFUNCSEPARATEPROC,            glStencilFuncSeparate) \
    X(PFNGLSTENCILOPSEPARATEPROC,              glStencilOpSeparate) \
    X(PFNGLSTENCILMASKSEPARATEPROC,            glStencilMaskSeparate) \
    X(PFNGLPOLYGONOFFSETCLAMPEXTPROC,          glPolygonOffsetClampEXT) \
    X(PFNGLCLIPCONTROLPROC,                    glClipControl) \
    X(PFNGLSAMPLEMASKIPROC,                    glSampleMaski) \
    X(PFNGLPROVOKINGVERTEXPROC,                glProvokingVertex) \
    X(PFNGLCLAMPCOLORPROC,                     glClampColor) \
    X(PFNGLFENCESYNCPROC,                      glFenceSync) \
    X(PFNGLCLIENTWAITSYNCPROC,                 glClientWaitSync) \
    X(PFNGLDELETESYNCPROC,                     glDeleteSync) \
    X(PFNGLGENQUERIESPROC,                     glGenQueries) \
    X(PFNGLDELETEQUERIESPROC,                  glDeleteQueries) \
    X(PFNGLBEGINQUERYPROC,                     glBeginQuery) \
    X(PFNGLENDQUERYPROC,                       glEndQuery) \
    X(PFNGLGETQUERYOBJECTUIVPROC,              glGetQueryObjectuiv) \
    X(PFNGLGETQUERYOBJECTUI64VPROC,            glGetQueryObjectui64v) \
    X(PFNGLQUERYCOUNTERPROC,                   glQueryCounter) \
    X(PFNGLGETINTEGER64VPROC,                  glGetInteger64v) \
    X(PFNGLGETINTEGERI_VPROC,                  glGetIntegeri_v) \
    X(PFNGLGETSTRINGIPROC,                     glGetStringi) \
    X(PFNGLTEXTUREBARRIERPROC,                 glTextureBarrier) \
    X(PFNGLDEBUGMESSAGECALLBACKPROC,           glDebugMessageCallback) \
    X(PFNGLDRAWARRAYSINDIRECTPROC,             glDrawArraysIndirect) \
    X(PFNGLDRAWELEMENTSINDIRECTPROC,           glDrawElementsIndirect) \
    X(PFNGLMULTIDRAWARRAYSINDIRECTPROC,        glMultiDrawArraysIndirect) \
    X(PFNGLMULTIDRAWELEMENTSINDIRECTPROC,      glMultiDrawElementsIndirect) \
    X(PFNGLMULTIDRAWARRAYSINDIRECTCOUNTPROC,   glMultiDrawArraysIndirectCount) \
    X(PFNGLMULTIDRAWELEMENTSINDIRECTCOUNTPROC, glMultiDrawElementsIndirectCount) \
    X(PFNGLDISPATCHCOMPUTEINDIRECTPROC,        glDispatchComputeIndirect) \
    X(PFNGLDRAWARRAYSINSTANCEDBASEINSTANCEPROC, glDrawArraysInstancedBaseInstance) \
    X(PFNGLDRAWELEMENTSINSTANCEDBASEVERTEXBASEINSTANCEPROC, glDrawElementsInstancedBaseVertexBaseInstance) \
    X(PFNGLCLEARBUFFERSUBDATAPROC,             glClearBufferSubData) \
    X(PFNGLPATCHPARAMETERIPROC,                glPatchParameteri) \
    X(PFNGLTRANSFORMFEEDBACKVARYINGSPROC,      glTransformFeedbackVaryings) \
    X(PFNGLBEGINTRANSFORMFEEDBACKPROC,         glBeginTransformFeedback) \
    X(PFNGLENDTRANSFORMFEEDBACKPROC,           glEndTransformFeedback) \
    X(PFNGLPAUSETRANSFORMFEEDBACKPROC,         glPauseTransformFeedback) \
    X(PFNGLRESUMETRANSFORMFEEDBACKPROC,        glResumeTransformFeedback) \
    X(PFNGLGENTRANSFORMFEEDBACKSPROC,          glGenTransformFeedbacks) \
    X(PFNGLBINDTRANSFORMFEEDBACKPROC,          glBindTransformFeedback) \
    X(PFNGLDELETETRANSFORMFEEDBACKSPROC,       glDeleteTransformFeedbacks) \
    X(PFNGLDRAWTRANSFORMFEEDBACKPROC,          glDrawTransformFeedback) \
    X(PFNGLDRAWTRANSFORMFEEDBACKINSTANCEDPROC, glDrawTransformFeedbackInstanced) \
    X(PFNGLBEGINQUERYINDEXEDPROC,              glBeginQueryIndexed) \
    X(PFNGLENDQUERYINDEXEDPROC,                glEndQueryIndexed) \
    X(PFNGLBEGINCONDITIONALRENDERPROC,         glBeginConditionalRender) \
    X(PFNGLENDCONDITIONALRENDERPROC,           glEndConditionalRender) \
    X(PFNGLVIEWPORTINDEXEDFPROC,               glViewportIndexedf) \
    X(PFNGLSCISSORINDEXEDPROC,                 glScissorIndexed) \
    X(PFNGLDEPTHRANGEINDEXEDPROC,              glDepthRangeIndexed) \
    X(PFNGLMINSAMPLESHADINGPROC,               glMinSampleShading) \
    X(PFNGLTEXBUFFERRANGEPROC,                 glTexBufferRange) \
    X(PFNGLTEXSTORAGE2DPROC,                   glTexStorage2D) \
    X(PFNGLTEXSTORAGE3DPROC,                   glTexStorage3D) \
    X(PFNGLTEXSTORAGE2DMULTISAMPLEPROC,        glTexStorage2DMultisample) \
    X(PFNGLTEXSTORAGE3DMULTISAMPLEPROC,        glTexStorage3DMultisample) \
    X(PFNGLTEXIMAGE3DMULTISAMPLEPROC,          glTexImage3DMultisample) \
    X(PFNGLTEXTUREVIEWPROC,                    glTextureView) \
    X(PFNGLGETINTERNALFORMATIVPROC,            glGetInternalformativ) \
    X(PFNGLUNIFORM1UIPROC,                     glUniform1ui) \
    X(PFNGLGETPROGRAMRESOURCEINDEXPROC,        glGetProgramResourceIndex) \
    X(PFNGLSHADERSTORAGEBLOCKBINDINGPROC,      glShaderStorageBlockBinding) \
    X(PFNGLGETTEXTUREHANDLEARBPROC,            glGetTextureHandleARB) \
    X(PFNGLGETTEXTURESAMPLERHANDLEARBPROC,     glGetTextureSamplerHandleARB) \
    X(PFNGLMAKETEXTUREHANDLERESIDENTARBPROC,   glMakeTextureHandleResidentARB) \
    X(PFNGLMAKETEXTUREHANDLENONRESIDENTARBPROC, glMakeTextureHandleNonResidentARB) \
    X(PFNGLUNIFORMHANDLEUI64ARBPROC,           glUniformHandleui64ARB) \
    X(PFNWGLCREATECONTEXTATTRIBSARBPROC,       wglCreateContextAttribsARB) \
    X(PFNWGLSWAPINTERVALEXTPROC,               wglSwapIntervalEXT) \
    X(PFNWGLGETEXTENSIONSSTRINGARBPROC,        wglGetExtensionsStringARB) \
    X(PFNWGLQUERYCURRENTRENDERERINTEGERWINEPROC, wglQueryCurrentRendererIntegerWINE)


  /**
   * \brief Backend mode
   */
  enum class Mode : uint32_t {
    None,
    Legacy,
    Main,
  };


  /**
   * \brief Optional features the backend makes use of
   */
  struct Features {
    bool bufferStorage          = false;
    bool clipControl            = false;
    bool computeShader          = false;
    bool sync                   = false;
    bool timerQuery             = false;
    bool baseVertex             = false;
    bool instancedArrays        = false;
    bool drawInstanced          = false;
    bool textureFloat           = false;
    bool textureRg              = false;
    bool textureSnorm           = false;
    bool textureSwizzle         = false;
    bool textureCompressionS3tc = false;
    bool textureCompressionRgtc = false;
    bool textureSrgbDecode      = false;
    bool textureBarrier         = false;
    bool depthClamp             = false;
    bool seamlessCubeMap        = false;
    bool seamlessCubeMapPerTexture = false;
    bool demoteToHelperInvocation = false;
    bool anisotropicFilter      = false;
    bool polygonOffsetClamp     = false;
    bool copyImage              = false;
    bool programBinary          = false;
    bool parallelShaderCompile  = false;
    bool drawBuffersBlend       = false;
    bool dualSourceBlend        = false;
    bool framebufferSrgb        = false;
    bool framebufferMultisample = false;
    bool textureMultisample     = false;
    bool depthBufferFloat       = false;
    bool packedDepthStencil     = false;
    bool provokingVertex        = false;
    bool gpuShader4             = false;
    bool debugOutput            = false;
    bool geometryShader         = false;
    bool transformFeedback      = false;
    bool transformFeedback2     = false;
    bool transformFeedback3     = false;
    bool pipelineStatistics     = false;
    bool conditionalRender      = false;
    bool viewportArray          = false;
    bool cubeMapArray           = false;
    bool sampleShading          = false;
    bool textureGather          = false;
    bool gpuShader5             = false;
    bool tessellation           = false;
    bool drawIndirect           = false;
    bool multiDrawIndirect      = false;
    bool indirectParameters     = false;
    bool baseInstance           = false;
    bool imageLoadStore         = false;
    bool storageBuffer          = false;
    bool clearBufferObject      = false;
    bool textureBufferRange     = false;
    bool textureCompressionBptc = false;
    bool textureSrgbR8          = false;
    bool textureSrgbRG8         = false;
    bool vertexType10f11f11f    = false;
    bool cullDistance           = false;
    bool stencilExport          = false;
    bool viewportLayerArray     = false;
    bool derivativeControl      = false;
    bool textureView            = false;
    bool textureStorageMultisample = false;
    bool stencilTexturing       = false;
    bool mirrorClampToEdge      = false;
    bool swapControlTear        = false;
    /// Texture handles, for stages that sample more textures than units
    bool bindlessTexture        = false;
    /// Signed normalized formats work as render targets, and blend
    bool renderSnorm            = false;
    bool blendSnorm             = false;
  };


  /**
   * \brief GL function table and capabilities
   */
  class Functions {

  public:

    #define DXGL_DECLARE_FN(type, name) type name = nullptr;
    DXGL_GL_FUNCTIONS(DXGL_DECLARE_FN)
    #undef DXGL_DECLARE_FN

    Mode      mode        = Mode::None;
    Features  features    = { };

    uint32_t  versionMajor = 0;
    uint32_t  versionMinor = 0;

    std::string vendor;
    std::string renderer;
    std::string version;

    uint32_t  pciVendorId   = 0;
    uint32_t  pciDeviceId   = 0;
    uint32_t  videoMemoryMb = 0;

    int32_t   maxTextureSize       = 0;
    int32_t   max3DTextureSize     = 0;
    int32_t   maxCubeMapSize       = 0;
    int32_t   maxArrayLayers       = 256;
    int32_t   maxTexelBufferSize   = 65536;
    int32_t   maxTextureUnits      = 0;
    /// Texture units of each stage: vertex, fragment, compute, geometry,
    /// hull and domain, in the order of the program shader slots
    int32_t   stageTextureUnits[6] = { };
    int32_t   maxVertexAttribs     = 0;
    int32_t   maxClipPlanes        = 0;
    int32_t   maxDrawBuffers       = 0;
    int32_t   maxSamples           = 0;
    uint32_t  sampleCountMask      = 1;
    int32_t   maxUniformBlockSize  = 0;
    int32_t   maxVertexUniforms    = 0;
    int32_t   maxFragmentUniforms  = 0;
    int32_t   uboAlignment         = 256;
    int32_t   ssboAlignment        = 256;
    int32_t   tboAlignment         = 256;
    int32_t   maxViewports         = 1;
    int32_t   maxClipDistances     = 0;
    int32_t   maxGeometryOutputVertices = 0;
    int32_t   maxXfbBuffers        = 0;
    int32_t   maxXfbComponents     = 0;
    int32_t   maxTessGenLevel      = 0;
    int32_t   maxImageUnits        = 0;
    int32_t   maxStorageBufferBindings = 0;
    int32_t   maxComputeSharedMemory = 0;
    int32_t   maxComputeInvocations = 0;
    int32_t   maxComputeWorkGroupSize[3] = { };
    int32_t   maxComputeWorkGroupCount[3] = { };
    float     maxAnisotropy        = 1.0f;
    float     maxLodBias           = 0.0f;
    float     pointSizeRange[2]    = { 1.0f, 1.0f };
    float     pointSizeGranularity = 0.0f;
    float     interpolationOffset[2] = { };
    int32_t   interpolationOffsetBits = 0;
    int32_t   texelOffset[2]       = { };
    int32_t   gatherOffset[2]      = { };
    int32_t   subpixelBits         = 0;
    int32_t   maxStageTextureUnits = 16;
    int32_t   maxStageUniformBlocks = 12;
    int32_t   maxStageStorageBlocks = 0;
    int32_t   maxStageImageUniforms = 0;
    int32_t   maxCombinedUniformBlocks = 0;
    int32_t   maxUniformBufferBindings = 0;
    int64_t   maxStorageBlockSize  = 0;
    int32_t   maxVertexOutputs     = 64;
    int32_t   maxFragmentInputs    = 64;
    int32_t   maxGeometryInputs    = 0;
    int32_t   maxGeometryOutputs   = 0;
    int32_t   maxGeometryTotalOutputs = 0;
    int32_t   maxGeometryInvocations = 0;
    int32_t   maxPatchVertices     = 0;
    int32_t   maxTessControlInputs = 0;
    int32_t   maxTessControlOutputs = 0;
    int32_t   maxTessPatchOutputs  = 0;
    int32_t   maxTessControlTotalOutputs = 0;
    int32_t   maxTessEvalInputs    = 0;
    int32_t   maxTessEvalOutputs   = 0;
    int32_t   maxCullDistances     = 0;
    int32_t   maxCombinedClipCull  = 0;
    int32_t   maxIntegerSamples    = 1;
    int32_t   maxSampleMaskWords   = 0;
    int32_t   maxDualSourceBuffers = 0;
    int64_t   maxElementIndex      = 0xffffff;

    void load(Mode forcedMode);

    bool hasExtension(const char* name) const;

    bool hasVersion(uint32_t major, uint32_t minor) const {
      return versionMajor > major
         || (versionMajor == major && versionMinor >= minor);
    }

    /**
     * \brief Highest D3D feature level the driver can fully back
     *
     * Returns 0 if D3D10 and later cannot run at all.
     */
    uint32_t d3dFeatureLevel() const;

    /**
     * \brief Parses a mode name
     *
     * \param [in] value Legacy, Main or Auto, in any case
     * \returns The mode, or \c Mode::None for Auto
     */
    static Mode parseMode(const std::string& value);

    static const char* modeName(Mode mode);

  private:

    std::unordered_set<std::string> m_extensions;

    void* getProc(const char* name) const;

    void loadExtensions();

    void loadFeatures();

    void loadLimits();

    Mode pickMode(Mode forcedMode) const;

  };

}

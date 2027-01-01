#pragma once

#include <array>
#include <unordered_map>
#include <vector>

#include "../dxvk/dxvk_constant_state.h"
#include "../dxvk/dxvk_limits.h"

#include "dxgl_context.h"
#include "dxgl_format.h"
#include "dxgl_program.h"

namespace dxvk {

  class DxvkDevice;

  /**
   * \brief Dirty state flags
   */
  enum class GlDirtyFlag : uint32_t {
    Framebuffer,
    Program,
    VertexInput,
    IndexBuffer,
    Viewport,
    Rasterizer,
    DepthStencil,
    Blend,
    BlendConstants,
    DepthBias,
    StencilRef,
    Multisample,
    LogicOp,
    PushConstants,
  };

  using GlDirtyFlags = Flags<GlDirtyFlag>;


  /**
   * \brief Framebuffer cache key
   */
  struct GlFramebufferKey {
    uint64_t colorViews[MaxNumRenderTargets] = { };
    uint64_t depthView = 0;

    bool eq(const GlFramebufferKey& other) const {
      bool eq = depthView == other.depthView;
      for (uint32_t i = 0; i < MaxNumRenderTargets; i++)
        eq &= colorViews[i] == other.colorViews[i];
      return eq;
    }

    size_t hash() const {
      DxvkHashState state;
      state.add(depthView);
      for (uint32_t i = 0; i < MaxNumRenderTargets; i++)
        state.add(colorViews[i]);
      return state;
    }
  };


  struct GlFramebuffer {
    GLuint              fbo = 0;
    std::vector<GLuint> textures;
    uint32_t            width  = 0;
    uint32_t            height = 0;
    uint32_t            colorMask = 0;
    bool                hasDepth = false;
    bool                hasStencil = false;
    bool                srgb = false;
    GLint               defaultSamples = -1;
  };


  /**
   * \brief GL thread state
   */
  class GlState {

  public:

    GlState(DxvkDevice* device);

    ~GlState();

    DxvkDevice*             device;
    const gl::Functions&    gl;

    HDC makeCurrent(HWND window);

    void setSwapInterval(int32_t interval);

    void resetPendingState();

    DxvkInputAssemblyState  ia = { };
    DxvkRasterizerState     rs = { };
    DxvkMultisampleState    ms = { };
    DxvkDepthStencilState   ds = { };
    DxvkLogicOpState        lo = { };
    DxvkBlendMode           blend[MaxNumRenderTargets] = { };
    DxvkBlendConstants      blendConstants = { };
    DxvkDepthBias           depthBias = { };
    uint32_t                stencilRef = 0;

    uint32_t                viewportCount = 0;
    VkViewport              viewports[MaxNumViewports] = { };
    VkRect2D                scissors[MaxNumViewports] = { };

    // Vertex, fragment, compute, geometry, hull, domain
    DxvkShader*             shaders[6] = { };
    uint32_t                specConstants[2][MaxNumSpecConstants] = { };
    uint32_t                specConstantMask[2] = { };

    alignas(4) char         pushData[MaxPushConstantSize] = { };

    std::array<GlBufferRange,    MaxNumResourceSlots> buffers = { };
    std::array<DxvkImageView*,   MaxNumResourceSlots> views = { };
    std::array<DxvkBufferView*,  MaxNumResourceSlots> bufferViews = { };
    std::array<DxvkBufferSliceHandle, MaxNumResourceSlots> bufferViewSlices = { };
    std::array<DxvkSampler*,     MaxNumResourceSlots> samplers = { };

    uint32_t                attributeCount = 0;
    uint32_t                bindingCount = 0;
    DxvkVertexAttribute     attributes[MaxNumVertexAttributes] = { };
    DxvkVertexBinding       bindings[MaxNumVertexBindings] = { };
    GlBufferRange           vertexBuffers[MaxNumVertexBindings] = { };
    uint32_t                vertexStrides[MaxNumVertexBindings] = { };

    GlBufferRange           indexBuffer = { };
    GlBufferRange           argBuffer = { };
    GlBufferRange           xfbBuffers[MaxNumXfbBuffers] = { };
    GlBufferRange           xfbCounters[MaxNumXfbBuffers] = { };
    GlBufferRange           cntBuffer = { };
    VkIndexType             indexType = VK_INDEX_TYPE_UINT16;

    DxvkImageView*          colorTargets[MaxNumRenderTargets] = { };
    DxvkImageView*          depthTarget = nullptr;

    GlDirtyFlags            dirty;

    void draw(
            uint32_t            vertexCount,
            uint32_t            instanceCount,
            uint32_t            firstVertex,
            uint32_t            firstInstance);

    void drawIndexed(
            uint32_t            indexCount,
            uint32_t            instanceCount,
            uint32_t            firstIndex,
            int32_t             vertexOffset,
            uint32_t            firstInstance);

    void drawIndirect(
            bool                indexed,
            VkDeviceSize        offset,
            uint32_t            count,
            uint32_t            stride,
      const GlBufferRange*      countBuffer,
            VkDeviceSize        countOffset);

    void drawAuto(
      const GlBufferRange&      counter,
            uint32_t            divisor,
            uint32_t            bias);

    void dispatch(
            uint32_t            x,
            uint32_t            y,
            uint32_t            z);

    void dispatchIndirect(
            VkDeviceSize        offset);

    void clearBuffer(
      const GlBufferRange&      range,
            VkFormat            format,
            VkClearColorValue   value);

    void readBuffer(
      const GlBufferRange&      range,
            VkDeviceSize        offset,
            VkDeviceSize        size,
            void*               dst);

    void clearView(
            DxvkImageView*      view,
            VkImageAspectFlags  aspects,
            VkClearValue        value,
      const VkRect2D*           rect);

    void blitImage(
            DxvkImage*          dstImage,
            DxvkImage*          srcImage,
      const VkImageBlit&        region,
            VkFilter            filter,
            VkFormat            format = VK_FORMAT_UNDEFINED);

    void copyImage(
            DxvkImage*          dstImage,
            VkImageSubresourceLayers dstSubresource,
            VkOffset3D          dstOffset,
            DxvkImage*          srcImage,
            VkImageSubresourceLayers srcSubresource,
            VkOffset3D          srcOffset,
            VkExtent3D          extent);

    void resolveImage(
            DxvkImage*          dstImage,
            DxvkImage*          srcImage,
      const VkImageResolve&     region,
            VkImageAspectFlags  aspects,
            VkFormat            format = VK_FORMAT_UNDEFINED);

    void copyBufferToImage(
            DxvkImage*          dstImage,
            VkImageSubresourceLayers dstSubresource,
            VkOffset3D          dstOffset,
            VkExtent3D          dstExtent,
      const GlBufferRange&      src,
            VkDeviceSize        rowPitch,
            VkDeviceSize        slicePitch,
            VkFormat            format);

    void copyImageToBuffer(
      const GlBufferRange&      dst,
            VkDeviceSize        rowPitch,
            VkDeviceSize        slicePitch,
            DxvkImage*          srcImage,
            VkImageSubresourceLayers srcSubresource,
            VkOffset3D          srcOffset,
            VkExtent3D          srcExtent,
            VkFormat            format);

    void copyBuffer(
      const GlBufferRange&      dst,
      const GlBufferRange&      src);

    void updateBuffer(
      const GlBufferRange&      dst,
      const void*               data);

    void generateMipmaps(
            DxvkImageView*      view);

    void presentTexture(
            GlTexture*          texture,
            uint32_t            width,
            uint32_t            height,
            HWND                window,
            int32_t             swapInterval);

    void textureBarrier();

    std::vector<DxvkGpuQuery*>* activeQueryList(DxvkGpuQuery* query);

    void beginQuery(DxvkGpuQuery* query, uint64_t revision);

    void endQuery(DxvkGpuQuery* query, uint64_t revision);

    void drawHud(
      const void*               vertexData,
            size_t              vertexCount,
            DxvkImageView*      fontView,
            VkExtent2D          surfaceSize,
            bool                textured);

    void blitGamma(
            DxvkImageView*      dstView,
            VkRect2D            dstRect,
            DxvkImageView*      srcView,
            VkRect2D            srcRect,
      const uint16_t*           gammaRamp,
            uint32_t            gammaCount,
            uint64_t            gammaRevision);

    void presentBlit(
            DxvkImageView*      dstView,
            DxvkImageView*      srcView,
            VkRect2D            srcRect);

    void forgetTexture(GLuint name);

    void forgetBuffer(GLuint name);

    void forgetSampler(GLuint name);

    void setBuffer(uint32_t slot, const GlBufferRange& range) {
      buffers[slot] = range;
      m_bufferVersions[slot] = m_programs.bumpVersion();
    }

    void setPushData(uint32_t offset, uint32_t size, const void* data) {
      std::memcpy(&pushData[offset], data, size);
      m_pushVersion += 1;
      dirty.set(GlDirtyFlag::PushConstants);
    }

    GlProgramCache& programs() {
      return m_programs;
    }

  private:

    // Swap chain blit waiting for present, so the back buffer can go
    // to the window directly instead of through the presenter image
    struct PendingBlit {
      Rc<DxvkImageView> dst;
      Rc<DxvkImageView> src;
      VkRect2D          srcRect = { };
    } m_pendingBlit;

    void resolvePendingBlit();

    HWND              m_window  = nullptr;
    HDC               m_dc      = nullptr;
    HGLRC             m_context = nullptr;
    HWND              m_currentWindow = nullptr;
    HDC               m_currentDc = nullptr;
    int32_t           m_swapInterval = -2;

    GLuint            m_vao = 0;
    GLuint            m_readFbo = 0;
    GLuint            m_drawFbo = 0;

    GlProgramCache    m_programs;

    std::unordered_map<GlFramebufferKey, GlFramebuffer, DxvkHash, DxvkEq> m_framebuffers;

    struct {
      GLuint          program   = 0;
      GLuint          fbo       = ~0u;
      GLuint          arrayBuffer = ~0u;
      uint32_t        enabledAttribs = 0;
      bool            srgbWrite = false;
      bool            scissor   = false;
      bool            depthClampEnabled = false;
      GLuint          textures[MaxGlBindings] = { };
      GLenum          textureTargets[MaxGlBindings] = { };
      GLuint          samplerObjects[MaxGlBindings] = { };
      GlBufferRange   uniformBuffers[MaxGlBindings] = { };
      GlBufferRange   storageBuffers[MaxGlBindings] = { };
    } m_applied;

    GlFramebuffer*    m_framebuffer = nullptr;
    GlProgram*        m_program = nullptr;
    GlProgram         m_nullProgram;
    GlProgram*        m_hudProgram[2] = { };
    GlProgram*        m_gammaProgram = nullptr;
    GLuint            m_gammaTexture = 0;
    uint64_t          m_gammaRevision = 0;
    GLuint            m_streamBuffer = 0;

    std::vector<DxvkGpuQuery*> m_activeQueries;
    std::vector<DxvkGpuQuery*> m_activeStats;
    std::vector<DxvkGpuQuery*> m_activeXfbQueries;

    std::array<uint64_t, MaxNumResourceSlots> m_bufferVersions = { };
    std::vector<char> m_uniformScratch;

    // Legacy user clip planes as last set in GL
    std::array<std::array<float, 4>, 8> m_clipPlanes = { };
    uint32_t          m_clipPlaneMask = 0;
    bool              m_shadeFlat     = false;

    void applyLegacyClipPlanes();

    GLuint m_defaultSampler = 0;

    // Texture handles by texture and sampler object, resident until either
    // goes away, and black textures for samplers with nothing bound
    std::unordered_map<uint64_t, GLuint64> m_textureHandles;
    std::unordered_map<GLenum, std::pair<GLuint, GLuint64>> m_nullTextures;

    GLuint64 getTextureHandle(GLuint texture, GLuint sampler, GLenum target);

    GLuint64 getNullTextureHandle(GLenum target);

    GLint handleUnit() const {
      return std::min(gl.maxTextureUnits, GLint(MaxGlBindings)) - 1;
    }

    void forgetTextureHandles(uint64_t mask, uint64_t value);

    struct {
      GLuint    texture = 0;
      GLenum    format  = 0;
      uint32_t  width   = 0;
      uint32_t  height  = 0;
    } m_resolveScratch;
    uint64_t          m_pushVersion = 1;

    float             m_posFixup[4] = { };
    uint64_t          m_posFixupVersion = 1;

    int32_t           m_appliedBaseVertex = 0;
    uint32_t          m_appliedBaseInstance = 0;
    uint32_t          m_appliedInputMask    = 0;
    bool              m_constantAttributes  = false;
    bool              m_noFragmentShader    = false;
    uint32_t          m_appliedRestartIndex = 0;
    uint32_t          m_appliedPatchVertices = 0;

    // Transform feedback that later draws to the same buffers can resume
    struct XfbSession {
      bool          active   = false;
      bool          bound    = false;
      bool          counting = false;
      GlProgram*    program  = nullptr;
      GLenum        primitive = GL_TRIANGLES;
      GlBufferRange buffers[MaxNumXfbBuffers] = { };
      GlBufferRange counters[MaxNumXfbBuffers] = { };
      uint32_t      offsets[MaxNumXfbBuffers] = { };
      std::vector<DxvkGpuQuery*> queries;
      std::shared_ptr<GlXfbQuerySet> set;
    };

    // Counter value the GPU still has to finish
    struct GlXfbPending {
      GlBufferRange counter;
      uint32_t      offset   = 0;
      uint32_t      stride   = 0;
      uint32_t      vertices = 0;
      uint32_t      stream   = 0;
      uint32_t      length   = 0;
      std::shared_ptr<GlXfbQuerySet> queries;
    };

    XfbSession        m_xfb;
    std::vector<GlXfbPending> m_xfbPending;
    std::vector<std::shared_ptr<GlXfbQuerySet>> m_xfbQueryPool;
    GlBufferStorage*  m_appliedIndexBuffer = nullptr;

    void createContext();

    void destroyContext();

    void applyFramebuffer();

    void applyProgram();

    void applyResources();

    void applyVertexInput(int32_t baseVertex, uint32_t baseInstance);

    void setRepeatedAttribute(GLuint location, const gl::VertexFormatInfo& format,
      const GlBufferRange& vb, VkDeviceSize offset);

    bool hasRepeatedAttributes() const;

    void applyRasterizerState();

    void applyDepthStencilState();

    void applyBlendState();

    void applyViewports();

    void applyPushConstants();

    void applySwizzle(const GlProgram::SwizzleBinding& binding, DxvkImageView* view);

    void applySign(const GlProgram::SwizzleBinding& binding, DxvkImageView* view);

    /// Vertices and instances a draw reads, all of them by default
    struct VertexRange {
      uint32_t firstVertex    = 0;
      uint32_t vertexCount    = ~0u;
      uint32_t firstInstance  = 0;
      uint32_t instanceCount  = ~0u;
    };

    VertexRange m_vertexRange;

    bool hasShadowedVertices() const;

    void uploadShadowedVertices();

    VertexRange indexedVertexRange(
            uint32_t            indexCount,
            uint32_t            firstIndex,
            int32_t             vertexOffset) const;

    static bool packClearTexel(
      const gl::FormatInfo&     format,
      const VkClearColorValue&  value,
            std::vector<uint8_t>& texel);

    void clearViewByUpload(
            DxvkImageView*      view,
      const VkClearColorValue&  value,
      const VkRect2D*           rect);

    /// Sample count of the bound attachments, one without any
    uint32_t framebufferSamples() const;

    void computeBoundMask(const DxvkShader* const* stages, uint32_t count, uint64_t* mask);

    void computeImageFormats(const DxvkShader* const* stages, uint32_t count, uint32_t* formats);

    static bool packClearValue(GLenum internalFormat, const VkClearColorValue& value, uint32_t* packed);

    void bindStorageImage(const GlProgram::ImageBinding& binding);

    void prepareDraw(int32_t baseVertex, uint32_t baseInstance);

    bool checkDraw(bool indexed);

    bool prepareDispatch();

    void bindIndexBuffer();

    void setDrawParams(int32_t baseVertex, bool builtin = false);

    void storageBarrier();

    bool beginXfb(GLenum mode);

    void endXfb();

    void flushXfb();

    GLenum getXfbPrimitive(GLenum mode) const;

    std::shared_ptr<GlXfbQuerySet> allocXfbQueries();

    void beginXfbQueries(const GlXfbQuerySet& set, bool written, bool generated);

    void endXfbQueries(bool written, bool generated);

    void countXfbQueries(const std::shared_ptr<GlXfbQuerySet>& set, bool written, int32_t rasterized);

    uint32_t getXfbCounter(const GlBufferRange& counter);

    void resolveXfbCounters(const GlBufferRange& range);

    void discardXfbCounters(const GlBufferRange& range);

    GlFramebuffer* getFramebuffer(const GlFramebufferKey& key);

    void bindScratchFramebuffer(GLenum target, GLuint fbo);

    GLuint getResolveScratch(GLenum internalFormat, uint32_t width, uint32_t height);

    void copyImageDepthColor(
            DxvkImage*          dstImage,
            VkImageSubresourceLayers dstSubresource,
            VkOffset3D          dstOffset,
            DxvkImage*          srcImage,
            VkImageSubresourceLayers srcSubresource,
            VkOffset3D          srcOffset,
            VkExtent3D          extent);

    GLuint getDefaultSampler();

    GLuint attachView(GLenum target, GLenum attachment, DxvkImageView* view, uint32_t layer = 0);

    GLuint attachLayeredView(GLenum target, GLenum attachment, DxvkImageView* view);

    void attachSubresource(GLenum target, GLenum attachment, DxvkImage* image,
      uint32_t mipLevel, uint32_t layer);

    void bindDrawFramebuffer(GLuint fbo);

    void setScissorEnabled(bool enabled);

    GlProgram* getBuiltinProgram(const char* vs, const char* fs);

  };

}

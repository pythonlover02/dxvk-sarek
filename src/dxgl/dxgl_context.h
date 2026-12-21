#pragma once

#include <array>
#include <vector>

#include "../dxvk/dxvk_bind_mask.h"
#include "../dxvk/dxvk_constant_state.h"
#include "../dxvk/dxvk_data.h"
#include "../dxvk/dxvk_limits.h"
#include "../dxvk/dxvk_pipelayout.h"
#include "../dxvk/dxvk_shader.h"

#include "dxgl_buffer.h"
#include "dxgl_cmdlist.h"
#include "dxgl_fence.h"
#include "dxgl_image.h"
#include "dxgl_objects.h"

namespace dxvk {

  class DxvkDevice;

  enum class DxvkBarrierControl : uint32_t {
    IgnoreWriteAfterWrite       = 1,
    IgnoreGraphicsBarriers      = 2,
  };

  using DxvkBarrierControlFlags = Flags<DxvkBarrierControl>;

  /**
   * \brief Physical buffer range captured at record time
   */
  struct GlBufferRange {
    GlBufferStorage*  storage = nullptr;
    VkDeviceSize      offset  = 0;
    VkDeviceSize      length  = 0;

    bool operator == (const GlBufferRange& other) const {
      return storage == other.storage
          && offset  == other.offset
          && length  == other.length;
    }

    bool operator != (const GlBufferRange& other) const {
      return !(*this == other);
    }
  };


  /**
   * \brief Context
   */
  class DxvkContext : public RcObject {

  public:

    DxvkContext(const Rc<DxvkDevice>& device);

    ~DxvkContext();

    void beginRecording(
      const Rc<DxvkCommandList>& cmdList);

    Rc<DxvkCommandList> endRecording();

    void flushCommandList();

    void beginQuery(
      const Rc<DxvkGpuQuery>&   query);

    void endQuery(
      const Rc<DxvkGpuQuery>&   query);

    void bindRenderTargets(
      const DxvkRenderTargets&  targets);

    void bindDrawBuffers(
      const DxvkBufferSlice&    argBuffer,
      const DxvkBufferSlice&    cntBuffer);

    void bindIndexBuffer(
      const DxvkBufferSlice&    buffer,
            VkIndexType         indexType);

    void bindResourceBuffer(
            uint32_t            slot,
      const DxvkBufferSlice&    buffer);

    void bindResourceView(
            uint32_t            slot,
      const Rc<DxvkImageView>&  imageView,
      const Rc<DxvkBufferView>& bufferView);

    void bindResourceSampler(
            uint32_t            slot,
      const Rc<DxvkSampler>&    sampler);

    void bindShader(
            VkShaderStageFlagBits stage,
      const Rc<DxvkShader>&     shader);

    void bindVertexBuffer(
            uint32_t            binding,
      const DxvkBufferSlice&    buffer,
            uint32_t            stride);

    void bindXfbBuffer(
            uint32_t            binding,
      const DxvkBufferSlice&    buffer,
      const DxvkBufferSlice&    counter);

    void blitImage(
      const Rc<DxvkImage>&      dstImage,
      const VkComponentMapping& dstMapping,
      const Rc<DxvkImage>&      srcImage,
      const VkComponentMapping& srcMapping,
      const VkImageBlit&        region,
            VkFilter            filter);

    void changeImageLayout(
      const Rc<DxvkImage>&      image,
            VkImageLayout       layout);

    void clearBuffer(
      const Rc<DxvkBuffer>&     buffer,
            VkDeviceSize        offset,
            VkDeviceSize        length,
            uint32_t            value);

    void clearBufferView(
      const Rc<DxvkBufferView>& bufferView,
            VkDeviceSize        offset,
            VkDeviceSize        length,
            VkClearColorValue   value);

    void clearRenderTarget(
      const Rc<DxvkImageView>&  imageView,
            VkImageAspectFlags  clearAspects,
            VkClearValue        clearValue);

    void clearImageView(
      const Rc<DxvkImageView>&  imageView,
            VkOffset3D          offset,
            VkExtent3D          extent,
            VkImageAspectFlags  aspect,
            VkClearValue        value);

    void copyBuffer(
      const Rc<DxvkBuffer>&     dstBuffer,
            VkDeviceSize        dstOffset,
      const Rc<DxvkBuffer>&     srcBuffer,
            VkDeviceSize        srcOffset,
            VkDeviceSize        numBytes);

    void copyBufferRegion(
      const Rc<DxvkBuffer>&     dstBuffer,
            VkDeviceSize        dstOffset,
            VkDeviceSize        srcOffset,
            VkDeviceSize        numBytes);

    void copyBufferToImage(
      const Rc<DxvkImage>&      dstImage,
            VkImageSubresourceLayers dstSubresource,
            VkOffset3D          dstOffset,
            VkExtent3D          dstExtent,
      const Rc<DxvkBuffer>&     srcBuffer,
            VkDeviceSize        srcOffset,
            VkDeviceSize        rowAlignment,
            VkDeviceSize        sliceAlignment);

    void copyImage(
      const Rc<DxvkImage>&      dstImage,
            VkImageSubresourceLayers dstSubresource,
            VkOffset3D          dstOffset,
      const Rc<DxvkImage>&      srcImage,
            VkImageSubresourceLayers srcSubresource,
            VkOffset3D          srcOffset,
            VkExtent3D          extent);

    void copyImageRegion(
      const Rc<DxvkImage>&      dstImage,
            VkImageSubresourceLayers dstSubresource,
            VkOffset3D          dstOffset,
            VkOffset3D          srcOffset,
            VkExtent3D          extent);

    void copyPackedBufferImage(
      const Rc<DxvkBuffer>&     dstBuffer,
            VkDeviceSize        dstBufferOffset,
            VkOffset3D          dstOffset,
            VkExtent3D          dstSize,
      const Rc<DxvkBuffer>&     srcBuffer,
            VkDeviceSize        srcBufferOffset,
            VkOffset3D          srcOffset,
            VkExtent3D          srcSize,
            VkExtent3D          extent,
            VkDeviceSize        elementSize);

    void copyImageToBuffer(
      const Rc<DxvkBuffer>&     dstBuffer,
            VkDeviceSize        dstOffset,
            VkDeviceSize        rowAlignment,
            VkDeviceSize        sliceAlignment,
      const Rc<DxvkImage>&      srcImage,
            VkImageSubresourceLayers srcSubresource,
            VkOffset3D          srcOffset,
            VkExtent3D          srcExtent);

    void copyDepthStencilImageToPackedBuffer(
      const Rc<DxvkBuffer>&     dstBuffer,
            VkDeviceSize        dstBufferOffset,
            VkOffset2D          dstOffset,
            VkExtent2D          dstExtent,
      const Rc<DxvkImage>&      srcImage,
            VkImageSubresourceLayers srcSubresource,
            VkOffset2D          srcOffset,
            VkExtent2D          srcExtent,
            VkFormat            format);

    void copyPackedBufferToDepthStencilImage(
      const Rc<DxvkImage>&      dstImage,
            VkImageSubresourceLayers dstSubresource,
            VkOffset2D          dstOffset,
            VkExtent2D          dstExtent,
      const Rc<DxvkBuffer>&     srcBuffer,
            VkDeviceSize        srcBufferOffset,
            VkOffset2D          srcOffset,
            VkExtent2D          srcExtent,
            VkFormat            format);

    void discardBuffer(
      const Rc<DxvkBuffer>&     buffer);

    void discardImageView(
      const Rc<DxvkImageView>&  imageView,
            VkImageAspectFlags  discardAspects);

    void dispatch(
            uint32_t            x,
            uint32_t            y,
            uint32_t            z);

    void dispatchIndirect(
            VkDeviceSize        offset);

    void draw(
            uint32_t            vertexCount,
            uint32_t            instanceCount,
            uint32_t            firstVertex,
            uint32_t            firstInstance);

    void drawIndexed(
            uint32_t            indexCount,
            uint32_t            instanceCount,
            uint32_t            firstIndex,
            uint32_t            vertexOffset,
            uint32_t            firstInstance);

    void drawIndirect(
            VkDeviceSize        offset,
            uint32_t            count,
            uint32_t            stride);

    void drawIndirectCount(
            VkDeviceSize        offset,
            VkDeviceSize        countOffset,
            uint32_t            maxCount,
            uint32_t            stride);

    void drawIndexedIndirect(
            VkDeviceSize        offset,
            uint32_t            count,
            uint32_t            stride);

    void drawIndexedIndirectCount(
            VkDeviceSize        offset,
            VkDeviceSize        countOffset,
            uint32_t            maxCount,
            uint32_t            stride);

    void drawIndirectXfb(
      const DxvkBufferSlice&    counterBuffer,
            uint32_t            counterDivisor,
            uint32_t            counterBias);

    void emitRenderTargetReadbackBarrier();

    void generateMipmaps(
      const Rc<DxvkImageView>&  imageView,
            VkFilter            filter);

    void initBuffer(
      const Rc<DxvkBuffer>&     buffer);

    void initImage(
      const Rc<DxvkImage>&      image,
      const VkImageSubresourceRange& subresources,
            VkImageLayout       initialLayout);

    void invalidateBuffer(
      const Rc<DxvkBuffer>&     buffer,
      const DxvkBufferSliceHandle& slice);

    void pushConstants(
            uint32_t            offset,
            uint32_t            size,
      const void*               data);

    void resolveImage(
      const Rc<DxvkImage>&      dstImage,
      const Rc<DxvkImage>&      srcImage,
      const VkImageResolve&     region,
            VkFormat            format);

    void resolveDepthStencilImage(
      const Rc<DxvkImage>&      dstImage,
      const Rc<DxvkImage>&      srcImage,
      const VkImageResolve&     region,
            VkResolveModeFlagBitsKHR  depthMode,
            VkResolveModeFlagBitsKHR  stencilMode);

    void transformImage(
      const Rc<DxvkImage>&      dstImage,
      const VkImageSubresourceRange& dstSubresources,
            VkImageLayout       srcLayout,
            VkImageLayout       dstLayout);

    void updateDepthStencilImage(
      const Rc<DxvkImage>&      image,
      const VkImageSubresourceLayers& subresources,
            VkOffset2D          imageOffset,
            VkExtent2D          imageExtent,
      const void*               data,
            VkDeviceSize        pitchPerRow,
            VkDeviceSize        pitchPerLayer,
            VkFormat            format);

    void updateBuffer(
      const Rc<DxvkBuffer>&     buffer,
            VkDeviceSize        offset,
            VkDeviceSize        size,
      const void*               data);

    void uploadBuffer(
      const Rc<DxvkBuffer>&     buffer,
      const void*               data);

    void uploadImage(
      const Rc<DxvkImage>&      image,
      const VkImageSubresourceLayers& subresources,
      const void*               data,
            VkDeviceSize        pitchPerRow,
            VkDeviceSize        pitchPerLayer);

    void setViewports(
            uint32_t            viewportCount,
      const VkViewport*         viewports,
      const VkRect2D*           scissorRects);

    void setBlendConstants(
            DxvkBlendConstants  blendConstants);

    void setDepthBias(
            DxvkDepthBias       depthBias);

    void setDepthBounds(
            DxvkDepthBounds     depthBounds);

    void setStencilReference(
            uint32_t            reference);

    void setInputAssemblyState(
      const DxvkInputAssemblyState& ia);

    void setInputLayout(
            uint32_t             attributeCount,
      const DxvkVertexAttribute* attributes,
            uint32_t             bindingCount,
      const DxvkVertexBinding*   bindings);

    void setRasterizerState(
      const DxvkRasterizerState& rs);

    void setMultisampleState(
      const DxvkMultisampleState& ms);

    void setDepthStencilState(
      const DxvkDepthStencilState& ds);

    void setLogicOpState(
      const DxvkLogicOpState&   lo);

    void setBlendMode(
            uint32_t            attachment,
      const DxvkBlendMode&      blendMode);

    void setSpecConstant(
            VkPipelineBindPoint pipeline,
            uint32_t            index,
            uint32_t            value);

    void setBarrierControl(
            DxvkBarrierControlFlags control);

    void signalGpuEvent(
      const Rc<DxvkGpuEvent>&   event);

    void writeTimestamp(
      const Rc<DxvkGpuQuery>&   query);

    void signal(
      const Rc<sync::Signal>&   signal,
            uint64_t            value);

    void signalFence(
      const Rc<DxvkFence>&      fence,
            uint64_t            value);

    void waitFence(
      const Rc<DxvkFence>&      fence,
            uint64_t            value);

    void launchCuKernelNVX(
      const VkCuLaunchInfoNVX&  nvxLaunchInfo,
      const std::vector<std::pair<Rc<DxvkBuffer>, DxvkAccessFlags>>& buffers,
      const std::vector<std::pair<Rc<DxvkImage>, DxvkAccessFlags>>& images);

    void beginDebugLabel(VkDebugUtilsLabelEXT *label);

    void endDebugLabel();

    void insertDebugLabel(VkDebugUtilsLabelEXT *label);

    void addStatCtr(DxvkStatCounter counter, uint64_t value) {
      if (m_cmd != nullptr)
        m_cmd->addStatCtr(counter, value);
    }

    template<typename T>
    void emitGlCommand(T&& command) {
      m_cmd->record(std::forward<T>(command));
    }

    void trackGlResource(const Rc<DxvkResource>& resource, DxvkAccess access) {
      m_cmd->trackResource(resource, access);
    }

    template<typename T>
    void trackGlObject(const Rc<T>& object) {
      m_cmd->trackObject(object);
    }

  private:

    struct BufferBinding {
      DxvkBufferSlice   slice;
      uint64_t          trackedList = 0;
    };

    struct ViewBinding {
      Rc<DxvkImageView>   imageView;
      Rc<DxvkBufferView>  bufferView;
      uint64_t            trackedList = 0;
    };

    struct SamplerBinding {
      Rc<DxvkSampler>   sampler;
      uint64_t          trackedList = 0;
    };

    struct VertexBinding {
      DxvkBufferSlice   slice;
      uint32_t          stride = 0;
      uint64_t          trackedList = 0;
    };

    Rc<DxvkDevice>          m_device;
    Rc<DxvkCommandList>     m_cmd;
    uint64_t                m_listId = 0;

    DxvkRenderTargets       m_renderTargets;

    // Vertex, fragment, compute, geometry, hull, domain
    Rc<DxvkShader>          m_shaders[6];

    std::array<BufferBinding,  MaxNumResourceSlots>    m_buffers;
    std::array<ViewBinding,    MaxNumResourceSlots>    m_views;
    std::array<SamplerBinding, MaxNumResourceSlots>    m_samplers;
    std::array<VertexBinding,  MaxNumVertexBindings>   m_vertexBuffers;
    BufferBinding           m_indexBuffer;
    BufferBinding           m_argBuffer;
    BufferBinding           m_cntBuffer;
    BufferBinding           m_xfbBuffers[MaxNumXfbBuffers];
    BufferBinding           m_xfbCounters[MaxNumXfbBuffers];
    VkIndexType             m_indexType = VK_INDEX_TYPE_UINT16;

    uint32_t                m_bufferSlotsUsed = 0;
    uint32_t                m_vertexBindingsUsed = 0;

    std::vector<Rc<DxvkGpuQuery>> m_activeQueries;

    // Replayed at the start of every command list.
    DxvkInputAssemblyState  m_ia = { };
    DxvkRasterizerState     m_rs = { };
    DxvkMultisampleState    m_ms = { };
    DxvkDepthStencilState   m_ds = { };
    DxvkLogicOpState        m_lo = { };
    DxvkBlendMode           m_blend[MaxNumRenderTargets] = { };
    DxvkBlendConstants      m_blendConstants = { };
    DxvkDepthBias           m_depthBias = { };
    uint32_t                m_stencilRef = 0;

    uint32_t                m_viewportCount = 0;
    VkViewport              m_viewports[MaxNumViewports] = { };
    VkRect2D                m_scissors[MaxNumViewports] = { };

    uint32_t                m_specConstants[2][MaxNumSpecConstants] = { };
    alignas(4) char         m_pushData[MaxPushConstantSize] = { };

    uint32_t                m_attributeCount = 0;
    uint32_t                m_bindingCount = 0;
    DxvkVertexAttribute     m_attributes[MaxNumVertexAttributes] = { };
    DxvkVertexBinding       m_bindings[MaxNumVertexBindings] = { };

    // Only mark resources used once a draw can actually read them,
    // otherwise anything left bound looks busy forever.
    std::vector<std::pair<Rc<DxvkResource>, DxvkAccess>> m_pendingUses;

    void markUsed(const Rc<DxvkResource>& resource, DxvkAccess access) {
      m_pendingUses.emplace_back(resource, access);
    }

    // Views count as written if a bound shader uses their slot for UAVs
    std::vector<std::pair<Rc<DxvkResource>, uint32_t>> m_pendingViewUses;

    void markViewUsed(const Rc<DxvkResource>& resource, uint32_t slot) {
      m_pendingViewUses.emplace_back(resource, slot);
    }

    bool isStorageSlot(uint32_t slot) const;

    void updateXfbStrides();

    void flushUses();

    void restoreState();

    void recordQueryPending();

    void emitBufferBinding(uint32_t slot);

    void emitViewBinding(uint32_t slot, bool rebindProgram);

    void emitVertexBinding(uint32_t binding);

    void emitIndexBinding();

    void emitDrawBufferBinding();

    void emitXfbBinding(uint32_t binding);

    void prepareBufferRead(const Rc<DxvkBuffer>& buffer);

    static GlBufferRange getRange(const DxvkBufferSlice& slice);

    static GlBufferRange getRange(const Rc<DxvkBuffer>& buffer, VkDeviceSize offset, VkDeviceSize length);

  };

}

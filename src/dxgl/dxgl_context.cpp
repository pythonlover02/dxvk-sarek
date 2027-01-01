#include <cstring>

#include "dxgl_context.h"
#include "dxgl_device.h"
#include "dxgl_state.h"

namespace dxvk {

  // Commands run on the GL thread later, so capture anything that can
  // change before then here, and only read immutable objects there.

  DxvkContext::DxvkContext(const Rc<DxvkDevice>& device)
  : m_device(device) {
    m_rs.polygonMode = VK_POLYGON_MODE_FILL;
    m_rs.cullMode = VK_CULL_MODE_NONE;
    m_rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    m_rs.depthClipEnable = VK_TRUE;
    m_rs.sampleCount = VK_SAMPLE_COUNT_1_BIT;
    m_ms.sampleMask = 0xFFFFFFFFu;
    m_ia.primitiveTopology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    for (uint32_t i = 0; i < MaxNumRenderTargets; i++)
      m_blend[i].writeMask = 0xF;
  }


  DxvkContext::~DxvkContext() {

  }


  void DxvkContext::beginRecording(const Rc<DxvkCommandList>& cmdList) {
    m_cmd = cmdList;
    m_listId += 1;
    m_pendingUses.clear();
    m_pendingViewUses.clear();

    restoreState();
  }


  void DxvkContext::flushUses() {
    for (auto& use : m_pendingUses)
      m_cmd->trackResource(use.first, use.second);

    for (auto& use : m_pendingViewUses)
      m_cmd->trackResource(use.first, isStorageSlot(use.second) ? DxvkAccess::Write : DxvkAccess::Read);

    m_pendingUses.clear();
    m_pendingViewUses.clear();
  }


  void DxvkContext::updateXfbStrides() {
    // DrawAuto divides the counter of a buffer by the stride the
    // last stream output draw wrote it with, as Vulkan does
    const DxvkShader* gs = m_shaders[3].ptr();

    if (!gs)
      return;

    for (uint32_t i = 0; i < MaxNumXfbBuffers; i++) {
      if (m_xfbBuffers[i].slice.defined())
        m_xfbBuffers[i].slice.buffer()->setXfbVertexStride(gs->info().xfbStrides[i]);
    }
  }


  bool DxvkContext::isStorageSlot(uint32_t slot) const {
    for (const auto& shader : m_shaders) {
      if (shader == nullptr)
        continue;

      const DxvkShaderCreateInfo& info = shader->info();

      for (uint32_t i = 0; i < info.resourceSlotCount; i++) {
        const DxvkResourceSlot& s = info.resourceSlots[i];

        if (s.slot != slot)
          continue;

        if (s.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
         || s.type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER
         || s.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER)
          return true;
      }
    }

    return false;
  }


  Rc<DxvkCommandList> DxvkContext::endRecording() {
    return std::exchange(m_cmd, nullptr);
  }


  void DxvkContext::flushCommandList() {
    m_device->submitCommandList(endRecording(), VK_NULL_HANDLE, VK_NULL_HANDLE);
    beginRecording(m_device->createCommandList());
  }


  void DxvkContext::restoreState() {
    // Contexts share the GL thread, so every list starts
    // by restoring everything this context has set.
    struct Snapshot {
      DxvkInputAssemblyState  ia;
      DxvkRasterizerState     rs;
      DxvkMultisampleState    ms;
      DxvkDepthStencilState   ds;
      DxvkLogicOpState        lo;
      DxvkBlendMode           blend[MaxNumRenderTargets];
      DxvkBlendConstants      blendConstants;
      DxvkDepthBias           depthBias;
      uint32_t                stencilRef;
      uint32_t                viewportCount;
      VkViewport              viewports[MaxNumViewports];
      VkRect2D                scissors[MaxNumViewports];
      uint32_t                specConstants[2][MaxNumSpecConstants];
      char                    pushData[MaxPushConstantSize];
      uint32_t                attributeCount;
      uint32_t                bindingCount;
      DxvkVertexAttribute     attributes[MaxNumVertexAttributes];
      DxvkVertexBinding       bindings[MaxNumVertexBindings];
      DxvkShader*             shaders[6];
      DxvkImageView*          colorTargets[MaxNumRenderTargets];
      DxvkImageView*          depthTarget;
    };

    auto snapshot = std::make_shared<Snapshot>();
    snapshot->ia = m_ia;
    snapshot->rs = m_rs;
    snapshot->ms = m_ms;
    snapshot->ds = m_ds;
    snapshot->lo = m_lo;
    std::memcpy(snapshot->blend, m_blend, sizeof(m_blend));
    snapshot->blendConstants = m_blendConstants;
    snapshot->depthBias = m_depthBias;
    snapshot->stencilRef = m_stencilRef;
    snapshot->viewportCount = m_viewportCount;
    std::memcpy(snapshot->viewports, m_viewports, sizeof(m_viewports));
    std::memcpy(snapshot->scissors, m_scissors, sizeof(m_scissors));
    std::memcpy(snapshot->specConstants, m_specConstants, sizeof(m_specConstants));
    std::memcpy(snapshot->pushData, m_pushData, sizeof(m_pushData));
    snapshot->attributeCount = m_attributeCount;
    snapshot->bindingCount = m_bindingCount;
    std::memcpy(snapshot->attributes, m_attributes, sizeof(m_attributes));
    std::memcpy(snapshot->bindings, m_bindings, sizeof(m_bindings));

    for (uint32_t i = 0; i < 6; i++) {
      snapshot->shaders[i] = m_shaders[i].ptr();

      if (m_shaders[i] != nullptr)
        m_cmd->trackObject(m_shaders[i]);
    }

    for (uint32_t i = 0; i < MaxNumRenderTargets; i++) {
      const auto& view = m_renderTargets.color[i].view;
      snapshot->colorTargets[i] = view.ptr();

      if (view != nullptr) {
        m_cmd->trackObject(view);
        markUsed(view->image(), DxvkAccess::Write);
      }
    }

    snapshot->depthTarget = m_renderTargets.depth.view.ptr();

    if (m_renderTargets.depth.view != nullptr) {
      m_cmd->trackObject(m_renderTargets.depth.view);
      markUsed(m_renderTargets.depth.view->image(), DxvkAccess::Write);
    }

    m_cmd->record([snapshot] (GlState& state) {
      state.resetPendingState();

      state.ia = snapshot->ia;
      state.rs = snapshot->rs;
      state.ms = snapshot->ms;
      state.ds = snapshot->ds;
      state.lo = snapshot->lo;
      std::memcpy(state.blend, snapshot->blend, sizeof(state.blend));
      state.blendConstants = snapshot->blendConstants;
      state.depthBias = snapshot->depthBias;
      state.stencilRef = snapshot->stencilRef;
      state.viewportCount = snapshot->viewportCount;
      std::memcpy(state.viewports, snapshot->viewports, sizeof(state.viewports));
      std::memcpy(state.scissors, snapshot->scissors, sizeof(state.scissors));
      std::memcpy(state.specConstants, snapshot->specConstants, sizeof(state.specConstants));
      state.setPushData(0, MaxPushConstantSize, snapshot->pushData);
      state.attributeCount = snapshot->attributeCount;
      state.bindingCount = snapshot->bindingCount;
      std::memcpy(state.attributes, snapshot->attributes, sizeof(state.attributes));
      std::memcpy(state.bindings, snapshot->bindings, sizeof(state.bindings));
      std::memcpy(state.shaders, snapshot->shaders, sizeof(state.shaders));
      std::memcpy(state.colorTargets, snapshot->colorTargets, sizeof(state.colorTargets));
      state.depthTarget = snapshot->depthTarget;
    });

    for (uint32_t i = 0; i < m_bufferSlotsUsed; i++) {
      if (m_buffers[i].slice.defined())
        emitBufferBinding(i);

      if (m_views[i].imageView != nullptr || m_views[i].bufferView != nullptr)
        emitViewBinding(i, false);

      if (m_samplers[i].sampler != nullptr) {
        m_cmd->trackObject(m_samplers[i].sampler);

        m_cmd->record([i, cSampler = m_samplers[i].sampler.ptr()] (GlState& state) {
          state.samplers[i] = cSampler;
        });
      }
    }

    for (uint32_t i = 0; i < m_vertexBindingsUsed; i++) {
      if (m_vertexBuffers[i].slice.defined())
        emitVertexBinding(i);
    }

    if (m_indexBuffer.slice.defined())
      emitIndexBinding();

    if (m_argBuffer.slice.defined() || m_cntBuffer.slice.defined())
      emitDrawBufferBinding();

    for (uint32_t i = 0; i < MaxNumXfbBuffers; i++) {
      if (m_xfbBuffers[i].slice.defined())
        emitXfbBinding(i);
    }
  }


  GlBufferRange DxvkContext::getRange(const DxvkBufferSlice& slice) {
    if (!slice.defined())
      return GlBufferRange();

    DxvkBufferSliceHandle handle = slice.getSliceHandle();

    GlBufferRange range;
    range.storage = handle.storage();
    range.offset  = handle.offset;
    range.length  = handle.length;
    return range;
  }


  GlBufferRange DxvkContext::getRange(const Rc<DxvkBuffer>& buffer, VkDeviceSize offset, VkDeviceSize length) {
    DxvkBufferSliceHandle handle = buffer->getSliceHandle(offset, length);

    GlBufferRange range;
    range.storage = handle.storage();
    range.offset  = handle.offset;
    range.length  = handle.length;
    return range;
  }


  void DxvkContext::emitBufferBinding(uint32_t slot) {
    const DxvkBufferSlice& slice = m_buffers[slot].slice;
    GlBufferRange range = getRange(slice);

    if (slice.defined()) {
      m_cmd->trackObject(slice.buffer());
      markViewUsed(slice.buffer(), slot);
    }

    m_cmd->record([slot, range] (GlState& state) {
      state.setBuffer(slot, range);
    });
  }


  void DxvkContext::emitVertexBinding(uint32_t binding) {
    const VertexBinding& vb = m_vertexBuffers[binding];
    GlBufferRange range = getRange(vb.slice);

    if (vb.slice.defined()) {
      m_cmd->trackObject(vb.slice.buffer());
      markUsed(vb.slice.buffer(), DxvkAccess::Read);
    }

    m_cmd->record([binding, range, stride = vb.stride] (GlState& state) {
      state.vertexBuffers[binding] = range;
      state.vertexStrides[binding] = stride;
      state.dirty.set(GlDirtyFlag::VertexInput);
    });
  }


  void DxvkContext::emitIndexBinding() {
    GlBufferRange range = getRange(m_indexBuffer.slice);

    if (m_indexBuffer.slice.defined()) {
      m_cmd->trackObject(m_indexBuffer.slice.buffer());
      markUsed(m_indexBuffer.slice.buffer(), DxvkAccess::Read);
    }

    m_cmd->record([range, type = m_indexType] (GlState& state) {
      state.indexBuffer = range;
      state.indexType = type;
      state.dirty.set(GlDirtyFlag::IndexBuffer);
    });
  }


  void DxvkContext::emitDrawBufferBinding() {
    GlBufferRange arg = getRange(m_argBuffer.slice);
    GlBufferRange cnt = getRange(m_cntBuffer.slice);

    if (m_argBuffer.slice.defined()) {
      m_cmd->trackObject(m_argBuffer.slice.buffer());
      markUsed(m_argBuffer.slice.buffer(), DxvkAccess::Read);
    }

    if (m_cntBuffer.slice.defined()) {
      m_cmd->trackObject(m_cntBuffer.slice.buffer());
      markUsed(m_cntBuffer.slice.buffer(), DxvkAccess::Read);
    }

    m_cmd->record([arg, cnt] (GlState& state) {
      state.argBuffer = arg;
      state.cntBuffer = cnt;
    });
  }


  void DxvkContext::beginQuery(const Rc<DxvkGpuQuery>& query) {
    uint64_t revision = query->begin();
    m_cmd->trackObject(query);

    m_cmd->record([cQuery = query.ptr(), revision] (GlState& state) {
      state.beginQuery(cQuery, revision);
    });

    m_activeQueries.push_back(query);
  }


  void DxvkContext::endQuery(const Rc<DxvkGpuQuery>& query) {
    uint64_t revision = query->revision();
    m_cmd->trackQuery(query);

    m_cmd->record([cQuery = query.ptr(), revision] (GlState& state) {
      state.endQuery(cQuery, revision);
    });

    auto entry = std::find(m_activeQueries.begin(), m_activeQueries.end(), query);

    if (entry != m_activeQueries.end())
      m_activeQueries.erase(entry);
  }


  void DxvkContext::bindRenderTargets(const DxvkRenderTargets& targets) {
    m_renderTargets = targets;

    DxvkImageView* color[MaxNumRenderTargets];

    for (uint32_t i = 0; i < MaxNumRenderTargets; i++) {
      color[i] = targets.color[i].view.ptr();

      if (targets.color[i].view != nullptr) {
        m_cmd->trackObject(targets.color[i].view);
        markUsed(targets.color[i].view->image(), DxvkAccess::Write);
      }
    }

    if (targets.depth.view != nullptr) {
      m_cmd->trackObject(targets.depth.view);
      markUsed(targets.depth.view->image(), DxvkAccess::Write);
    }

    std::array<DxvkImageView*, MaxNumRenderTargets> colorViews;
    std::copy(std::begin(color), std::end(color), colorViews.begin());

    m_cmd->record([colorViews, depth = targets.depth.view.ptr()] (GlState& state) {
      std::copy(colorViews.begin(), colorViews.end(), state.colorTargets);
      state.depthTarget = depth;
      state.dirty.set(GlDirtyFlag::Framebuffer, GlDirtyFlag::Program, GlDirtyFlag::Blend);
    });
  }


  void DxvkContext::bindDrawBuffers(const DxvkBufferSlice& argBuffer, const DxvkBufferSlice& cntBuffer) {
    m_argBuffer.slice = argBuffer;
    m_cntBuffer.slice = cntBuffer;
    emitDrawBufferBinding();
  }


  void DxvkContext::bindIndexBuffer(const DxvkBufferSlice& buffer, VkIndexType indexType) {
    m_indexBuffer.slice = buffer;
    m_indexType = indexType;
    emitIndexBinding();
  }


  void DxvkContext::bindResourceBuffer(uint32_t slot, const DxvkBufferSlice& buffer) {
    m_buffers[slot].slice = buffer;
    m_bufferSlotsUsed = std::max(m_bufferSlotsUsed, slot + 1);
    emitBufferBinding(slot);

    m_cmd->record([] (GlState& state) {
      state.dirty.set(GlDirtyFlag::Program);
    });
  }


  static VkFormat storageViewFormat(const Rc<DxvkImageView>& imageView, const Rc<DxvkBufferView>& bufferView) {
    if (imageView != nullptr && (imageView->info().usage & VK_IMAGE_USAGE_STORAGE_BIT))
      return imageView->info().format;

    if (bufferView != nullptr && (bufferView->buffer()->info().usage & VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT))
      return bufferView->info().format;

    return VK_FORMAT_UNDEFINED;
  }


  void DxvkContext::bindResourceView(
          uint32_t            slot,
    const Rc<DxvkImageView>&  imageView,
    const Rc<DxvkBufferView>& bufferView) {
    bool wasBound = m_views[slot].imageView != nullptr || m_views[slot].bufferView != nullptr;
    bool isBound  = imageView != nullptr || bufferView != nullptr;

    // Programs depend on the format of storage views, see computeImageFormats
    bool formatChanged = storageViewFormat(m_views[slot].imageView, m_views[slot].bufferView)
                      != storageViewFormat(imageView, bufferView);

    m_views[slot].imageView  = imageView;
    m_views[slot].bufferView = bufferView;
    m_bufferSlotsUsed = std::max(m_bufferSlotsUsed, slot + 1);

    emitViewBinding(slot, wasBound != isBound || formatChanged);
  }


  void DxvkContext::emitViewBinding(uint32_t slot, bool rebindProgram) {
    const Rc<DxvkImageView>& imageView = m_views[slot].imageView;
    const Rc<DxvkBufferView>& bufferView = m_views[slot].bufferView;

    // The GL thread runs behind, by then the buffer may have been renamed
    // again. Like buffer bindings, the view reads the slice current here.
    DxvkBufferSliceHandle slice = { };

    if (imageView != nullptr) {
      m_cmd->trackObject(imageView);
      markViewUsed(imageView->image(), slot);
    }

    if (bufferView != nullptr) {
      m_cmd->trackObject(bufferView);
      markViewUsed(bufferView->buffer(), slot);
      slice = bufferView->getSliceHandle();
    }

    m_cmd->record([slot, rebindProgram, slice,
      cImageView  = imageView.ptr(),
      cBufferView = bufferView.ptr()
    ] (GlState& state) {
      state.views[slot] = cImageView;
      state.bufferViews[slot] = cBufferView;
      state.bufferViewSlices[slot] = slice;

      if (rebindProgram)
        state.dirty.set(GlDirtyFlag::Program);
    });
  }


  void DxvkContext::bindResourceSampler(uint32_t slot, const Rc<DxvkSampler>& sampler) {
    m_samplers[slot].sampler = sampler;
    m_bufferSlotsUsed = std::max(m_bufferSlotsUsed, slot + 1);

    if (sampler != nullptr)
      m_cmd->trackObject(sampler);

    m_cmd->record([slot, cSampler = sampler.ptr()] (GlState& state) {
      state.samplers[slot] = cSampler;
    });
  }


  void DxvkContext::bindShader(VkShaderStageFlagBits stage, const Rc<DxvkShader>& shader) {
    uint32_t index;

    switch (stage) {
      case VK_SHADER_STAGE_VERTEX_BIT:                  index = 0; break;
      case VK_SHADER_STAGE_FRAGMENT_BIT:                index = 1; break;
      case VK_SHADER_STAGE_COMPUTE_BIT:                 index = 2; break;
      case VK_SHADER_STAGE_GEOMETRY_BIT:                index = 3; break;
      case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:    index = 4; break;
      case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: index = 5; break;
      default: return;
    }

    m_shaders[index] = shader;

    if (shader != nullptr)
      m_cmd->trackObject(shader);

    m_cmd->record([index, cShader = shader.ptr()] (GlState& state) {
      state.shaders[index] = cShader;
      state.dirty.set(GlDirtyFlag::Program);
    });
  }


  void DxvkContext::bindVertexBuffer(uint32_t binding, const DxvkBufferSlice& buffer, uint32_t stride) {
    if (binding >= MaxNumVertexBindings)
      return;

    m_vertexBuffers[binding].slice = buffer;
    m_vertexBuffers[binding].stride = stride;
    m_vertexBindingsUsed = std::max(m_vertexBindingsUsed, binding + 1);
    emitVertexBinding(binding);
  }


  void DxvkContext::bindXfbBuffer(uint32_t binding, const DxvkBufferSlice& buffer, const DxvkBufferSlice& counter) {
    if (binding >= MaxNumXfbBuffers)
      return;

    m_xfbBuffers[binding].slice = buffer;
    m_xfbCounters[binding].slice = counter;
    emitXfbBinding(binding);
  }


  void DxvkContext::emitXfbBinding(uint32_t binding) {
    const DxvkBufferSlice& buffer = m_xfbBuffers[binding].slice;
    const DxvkBufferSlice& counter = m_xfbCounters[binding].slice;

    if (buffer.defined()) {
      m_cmd->trackObject(buffer.buffer());
      markUsed(buffer.buffer(), DxvkAccess::Write);
    }

    if (counter.defined()) {
      m_cmd->trackObject(counter.buffer());
      markUsed(counter.buffer(), DxvkAccess::Write);
    }

    m_cmd->record([binding, cBuffer = getRange(buffer), cCounter = getRange(counter)] (GlState& state) {
      state.xfbBuffers[binding] = cBuffer;
      state.xfbCounters[binding] = cCounter;
    });
  }


  void DxvkContext::blitImage(
    const Rc<DxvkImage>&      dstImage,
    const VkComponentMapping& dstMapping,
    const Rc<DxvkImage>&      srcImage,
    const VkComponentMapping& srcMapping,
    const VkImageBlit&        region,
          VkFilter            filter) {
    m_cmd->trackResource(dstImage, DxvkAccess::Write);
    m_cmd->trackResource(srcImage, DxvkAccess::Read);

    m_cmd->record([cDst = dstImage.ptr(), cSrc = srcImage.ptr(), region, filter] (GlState& state) {
      state.blitImage(cDst, cSrc, region, filter);
    });
  }


  void DxvkContext::changeImageLayout(const Rc<DxvkImage>& image, VkImageLayout layout) {
    image->setLayout(layout);
  }


  void DxvkContext::clearBuffer(
    const Rc<DxvkBuffer>&     buffer,
          VkDeviceSize        offset,
          VkDeviceSize        length,
          uint32_t            value) {
    std::vector<uint32_t> data(size_t(length / sizeof(uint32_t)), value);
    updateBuffer(buffer, offset, length, data.data());
  }


  void DxvkContext::clearBufferView(
    const Rc<DxvkBufferView>& bufferView,
          VkDeviceSize        offset,
          VkDeviceSize        length,
          VkClearColorValue   value) {
    m_cmd->trackResource(bufferView->buffer(), DxvkAccess::Write);
    m_cmd->trackObject(bufferView);

    VkDeviceSize elementSize = bufferView->formatInfo()->elementSize;
    GlBufferRange range = getRange(bufferView->buffer(),
      bufferView->info().rangeOffset + offset * elementSize, length * elementSize);

    m_cmd->record([range, format = bufferView->info().format, value] (GlState& state) {
      state.clearBuffer(range, format, value);
    });
  }


  void DxvkContext::clearRenderTarget(
    const Rc<DxvkImageView>&  imageView,
          VkImageAspectFlags  clearAspects,
          VkClearValue        clearValue) {
    m_cmd->trackResource(imageView->image(), DxvkAccess::Write);
    m_cmd->trackObject(imageView);

    m_cmd->record([cView = imageView.ptr(), clearAspects, clearValue] (GlState& state) {
      state.clearView(cView, clearAspects, clearValue, nullptr);
    });
  }


  void DxvkContext::clearImageView(
    const Rc<DxvkImageView>&  imageView,
          VkOffset3D          offset,
          VkExtent3D          extent,
          VkImageAspectFlags  aspect,
          VkClearValue        value) {
    m_cmd->trackResource(imageView->image(), DxvkAccess::Write);
    m_cmd->trackObject(imageView);

    VkRect2D rect = { { offset.x, offset.y }, { extent.width, extent.height } };

    m_cmd->record([cView = imageView.ptr(), aspect, value, rect] (GlState& state) {
      state.clearView(cView, aspect, value, &rect);
    });
  }


  void DxvkContext::copyBuffer(
    const Rc<DxvkBuffer>&     dstBuffer,
          VkDeviceSize        dstOffset,
    const Rc<DxvkBuffer>&     srcBuffer,
          VkDeviceSize        srcOffset,
          VkDeviceSize        numBytes) {
    if (!numBytes)
      return;

    m_cmd->trackResource(dstBuffer, DxvkAccess::Write);
    m_cmd->trackResource(srcBuffer, DxvkAccess::Read);

    GlBufferRange dst = getRange(dstBuffer, dstOffset, numBytes);
    GlBufferRange src = getRange(srcBuffer, srcOffset, numBytes);

    m_cmd->record([dst, src] (GlState& state) {
      state.copyBuffer(dst, src);
    });
  }


  void DxvkContext::copyBufferRegion(
    const Rc<DxvkBuffer>&     dstBuffer,
          VkDeviceSize        dstOffset,
          VkDeviceSize        srcOffset,
          VkDeviceSize        numBytes) {
    copyBuffer(dstBuffer, dstOffset, dstBuffer, srcOffset, numBytes);
  }


  /**
   * \brief Buffer pitches for image copies
   */
  static void computeCopyPitch(
    const Rc<DxvkImage>&      image,
          VkFormat            format,
          VkExtent3D          extent,
          VkDeviceSize        rowAlignment,
          VkDeviceSize        sliceAlignment,
          VkDeviceSize&       rowPitch,
          VkDeviceSize&       slicePitch) {
    const DxvkFormatInfo* formatInfo = imageFormatInfo(format);
    VkExtent3D blockCount = util::computeBlockCount(extent, formatInfo->blockSize);
    VkDeviceSize elementSize = formatInfo->elementSize;

    rowPitch = blockCount.width * elementSize;

    if (rowAlignment > elementSize)
      rowPitch = rowAlignment >= rowPitch ? rowAlignment : align(rowPitch, rowAlignment);

    slicePitch = blockCount.height * rowPitch;

    if (image->info().type == VK_IMAGE_TYPE_3D && sliceAlignment > elementSize)
      slicePitch = sliceAlignment >= slicePitch ? sliceAlignment : align(slicePitch, sliceAlignment);
  }


  /**
   * \brief Region of a plane in the image holding it
   *
   * Copies address multi-plane images in pixels of the image,
   * the plane images have the size of the plane.
   */
  static void computePlaneRegion(
    const Rc<DxvkImage>&      image,
          VkImageAspectFlags  aspect,
          VkOffset3D&         offset,
          VkExtent3D&         extent) {
    const DxvkPlaneFormatInfo& plane = image->formatInfo()->planes[vk::getPlaneIndex(aspect)];
    offset.x /= int32_t(plane.blockSize.width);
    offset.y /= int32_t(plane.blockSize.height);
    extent.width  /= plane.blockSize.width;
    extent.height /= plane.blockSize.height;
  }


  void DxvkContext::copyBufferToImage(
    const Rc<DxvkImage>&      dstImage,
          VkImageSubresourceLayers dstSubresource,
          VkOffset3D          dstOffset,
          VkExtent3D          dstExtent,
    const Rc<DxvkBuffer>&     srcBuffer,
          VkDeviceSize        srcOffset,
          VkDeviceSize        rowAlignment,
          VkDeviceSize        sliceAlignment) {
    m_cmd->trackResource(dstImage, DxvkAccess::Write);
    m_cmd->trackResource(srcBuffer, DxvkAccess::Read);

    // Each layer holds the planes one after another, same as on Vulkan
    if (dstImage->isMultiPlane()) {
      VkDeviceSize layerOffset = srcOffset;

      for (uint32_t i = 0; i < dstSubresource.layerCount; i++) {
        VkDeviceSize planeOffset = layerOffset;

        for (auto aspects = dstSubresource.aspectMask; aspects; ) {
          VkImageAspectFlags aspect = vk::getNextAspect(aspects);
          Rc<DxvkImage> plane = dstImage->plane(aspect);

          VkImageSubresourceLayers layer = { VK_IMAGE_ASPECT_COLOR_BIT,
            dstSubresource.mipLevel, dstSubresource.baseArrayLayer + i, 1 };
          VkOffset3D offset = dstOffset;
          VkExtent3D extent = dstExtent;
          computePlaneRegion(dstImage, aspect, offset, extent);

          copyBufferToImage(plane, layer, offset, extent,
            srcBuffer, planeOffset, rowAlignment, sliceAlignment);

          VkDeviceSize rowPitch, slicePitch;
          computeCopyPitch(plane, plane->info().format, extent, rowAlignment, sliceAlignment, rowPitch, slicePitch);
          planeOffset += slicePitch * extent.depth;
        }

        VkDeviceSize layerPitch = planeOffset - layerOffset;

        if (sliceAlignment)
          layerPitch = sliceAlignment >= layerPitch ? sliceAlignment : align(layerPitch, sliceAlignment);

        layerOffset += layerPitch;
      }

      return;
    }

    VkFormat format = dstImage->info().format;
    VkDeviceSize rowPitch, slicePitch;
    computeCopyPitch(dstImage, format, dstExtent, rowAlignment, sliceAlignment, rowPitch, slicePitch);

    VkDeviceSize size = slicePitch * std::max(dstExtent.depth, std::max(dstSubresource.layerCount, 1u));
    GlBufferRange src = getRange(srcBuffer, srcOffset, size);

    m_cmd->record([cDst = dstImage.ptr(), dstSubresource, dstOffset, dstExtent,
      src, rowPitch, slicePitch, format] (GlState& state) {
      state.copyBufferToImage(cDst, dstSubresource, dstOffset, dstExtent,
        src, rowPitch, slicePitch, format);
    });
  }


  void DxvkContext::copyImage(
    const Rc<DxvkImage>&      dstImage,
          VkImageSubresourceLayers dstSubresource,
          VkOffset3D          dstOffset,
    const Rc<DxvkImage>&      srcImage,
          VkImageSubresourceLayers srcSubresource,
          VkOffset3D          srcOffset,
          VkExtent3D          extent) {
    m_cmd->trackResource(dstImage, DxvkAccess::Write);
    m_cmd->trackResource(srcImage, DxvkAccess::Read);

    // One copy per plane. Like Vulkan, the region is in pixels of the
    // image when the destination has planes, and in pixels of the plane
    // when only the source has them.
    if (dstImage->isMultiPlane() || srcImage->isMultiPlane()) {
      VkImageAspectFlags aspectMask = dstImage->isMultiPlane()
        ? dstSubresource.aspectMask : srcSubresource.aspectMask;

      for (auto aspects = aspectMask; aspects; ) {
        VkImageAspectFlags aspect = vk::getNextAspect(aspects);

        VkImageSubresourceLayers dstLayers = dstSubresource;
        VkImageSubresourceLayers srcLayers = srcSubresource;
        VkOffset3D dstPlaneOffset = dstOffset;
        VkOffset3D srcPlaneOffset = srcOffset;
        VkExtent3D planeExtent = extent;

        if (dstImage->isMultiPlane()) {
          computePlaneRegion(dstImage, aspect, dstPlaneOffset, planeExtent);
          VkExtent3D srcExtent = extent;
          computePlaneRegion(dstImage, aspect, srcPlaneOffset, srcExtent);
          dstLayers.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        }

        if (srcImage->isMultiPlane())
          srcLayers.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;

        copyImage(dstImage->plane(aspect), dstLayers, dstPlaneOffset,
          srcImage->plane(aspect), srcLayers, srcPlaneOffset, planeExtent);
      }

      return;
    }

    m_cmd->record([cDst = dstImage.ptr(), dstSubresource, dstOffset,
      cSrc = srcImage.ptr(), srcSubresource, srcOffset, extent] (GlState& state) {
      state.copyImage(cDst, dstSubresource, dstOffset, cSrc, srcSubresource, srcOffset, extent);
    });
  }


  void DxvkContext::copyImageRegion(
    const Rc<DxvkImage>&      dstImage,
          VkImageSubresourceLayers dstSubresource,
          VkOffset3D          dstOffset,
          VkOffset3D          srcOffset,
          VkExtent3D          extent) {
    // Regions of one subresource may overlap, which GL copies do not
    // allow, so go through a temporary image.
    DxvkImageCreateInfo info = dstImage->info();
    info.extent = extent;
    info.mipLevels = 1;
    info.numLayers = dstSubresource.layerCount;
    info.flags = 0;

    Rc<DxvkImage> tmpImage = m_device->createImage(info, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

    VkImageSubresourceLayers tmpSubresource = dstSubresource;
    tmpSubresource.mipLevel = 0;
    tmpSubresource.baseArrayLayer = 0;

    copyImage(tmpImage, tmpSubresource, VkOffset3D { 0, 0, 0 },
      dstImage, dstSubresource, srcOffset, extent);
    copyImage(dstImage, dstSubresource, dstOffset,
      tmpImage, tmpSubresource, VkOffset3D { 0, 0, 0 }, extent);
  }


  void DxvkContext::copyPackedBufferImage(
    const Rc<DxvkBuffer>&     dstBuffer,
          VkDeviceSize        dstBufferOffset,
          VkOffset3D          dstOffset,
          VkExtent3D          dstSize,
    const Rc<DxvkBuffer>&     srcBuffer,
          VkDeviceSize        srcBufferOffset,
          VkOffset3D          srcOffset,
          VkExtent3D          srcSize,
          VkExtent3D          extent,
          VkDeviceSize        elementSize) {
    m_cmd->trackResource(dstBuffer, DxvkAccess::Write);
    m_cmd->trackResource(srcBuffer, DxvkAccess::Read);

    std::vector<std::pair<GlBufferRange, GlBufferRange>> rows;
    rows.reserve(extent.height * extent.depth);

    VkDeviceSize rowSize = extent.width * elementSize;

    for (uint32_t z = 0; z < extent.depth; z++) {
      for (uint32_t y = 0; y < extent.height; y++) {
        VkDeviceSize dstElement = (VkDeviceSize(dstOffset.z + z) * dstSize.height
          + VkDeviceSize(dstOffset.y + y)) * dstSize.width + VkDeviceSize(dstOffset.x);
        VkDeviceSize srcElement = (VkDeviceSize(srcOffset.z + z) * srcSize.height
          + VkDeviceSize(srcOffset.y + y)) * srcSize.width + VkDeviceSize(srcOffset.x);

        rows.emplace_back(
          getRange(dstBuffer, dstBufferOffset + dstElement * elementSize, rowSize),
          getRange(srcBuffer, srcBufferOffset + srcElement * elementSize, rowSize));
      }
    }

    m_cmd->record([rows = std::move(rows)] (GlState& state) {
      for (const auto& row : rows)
        state.copyBuffer(row.first, row.second);
    });
  }


  void DxvkContext::copyImageToBuffer(
    const Rc<DxvkBuffer>&     dstBuffer,
          VkDeviceSize        dstOffset,
          VkDeviceSize        rowAlignment,
          VkDeviceSize        sliceAlignment,
    const Rc<DxvkImage>&      srcImage,
          VkImageSubresourceLayers srcSubresource,
          VkOffset3D          srcOffset,
          VkExtent3D          srcExtent) {
    m_cmd->trackResource(dstBuffer, DxvkAccess::Write);
    m_cmd->trackResource(srcImage, DxvkAccess::Read);

    // Each layer holds the planes one after another, same as on Vulkan
    if (srcImage->isMultiPlane()) {
      VkDeviceSize layerOffset = dstOffset;

      for (uint32_t i = 0; i < srcSubresource.layerCount; i++) {
        VkDeviceSize planeOffset = layerOffset;

        for (auto aspects = srcSubresource.aspectMask; aspects; ) {
          VkImageAspectFlags aspect = vk::getNextAspect(aspects);
          Rc<DxvkImage> plane = srcImage->plane(aspect);

          VkImageSubresourceLayers layer = { VK_IMAGE_ASPECT_COLOR_BIT,
            srcSubresource.mipLevel, srcSubresource.baseArrayLayer + i, 1 };
          VkOffset3D offset = srcOffset;
          VkExtent3D extent = srcExtent;
          computePlaneRegion(srcImage, aspect, offset, extent);

          copyImageToBuffer(dstBuffer, planeOffset, rowAlignment, sliceAlignment,
            plane, layer, offset, extent);

          VkDeviceSize rowPitch, slicePitch;
          computeCopyPitch(plane, plane->info().format, extent, rowAlignment, sliceAlignment, rowPitch, slicePitch);
          planeOffset += slicePitch * extent.depth;
        }

        VkDeviceSize layerPitch = planeOffset - layerOffset;

        if (sliceAlignment)
          layerPitch = sliceAlignment >= layerPitch ? sliceAlignment : align(layerPitch, sliceAlignment);

        layerOffset += layerPitch;
      }

      return;
    }

    VkFormat format = srcImage->info().format;
    VkDeviceSize rowPitch, slicePitch;
    computeCopyPitch(srcImage, format, srcExtent, rowAlignment, sliceAlignment, rowPitch, slicePitch);

    VkDeviceSize size = slicePitch * std::max(srcExtent.depth, std::max(srcSubresource.layerCount, 1u));
    GlBufferRange dst = getRange(dstBuffer, dstOffset, size);

    m_cmd->record([dst, rowPitch, slicePitch, cSrc = srcImage.ptr(),
      srcSubresource, srcOffset, srcExtent, format] (GlState& state) {
      state.copyImageToBuffer(dst, rowPitch, slicePitch, cSrc,
        srcSubresource, srcOffset, srcExtent, format);
    });
  }


  void DxvkContext::copyDepthStencilImageToPackedBuffer(
    const Rc<DxvkBuffer>&     dstBuffer,
          VkDeviceSize        dstBufferOffset,
          VkOffset2D          dstOffset,
          VkExtent2D          dstExtent,
    const Rc<DxvkImage>&      srcImage,
          VkImageSubresourceLayers srcSubresource,
          VkOffset2D          srcOffset,
          VkExtent2D          srcExtent,
          VkFormat            format) {
    m_cmd->trackResource(dstBuffer, DxvkAccess::Write);
    m_cmd->trackResource(srcImage, DxvkAccess::Read);

    // The state tracker repacks D24S8 into the DXGI layout
    const DxvkFormatInfo* formatInfo = imageFormatInfo(format);
    VkDeviceSize rowPitch = dstExtent.width * formatInfo->elementSize;
    VkDeviceSize offset = dstBufferOffset + (dstOffset.y * dstExtent.width + dstOffset.x) * formatInfo->elementSize;
    GlBufferRange dst = getRange(dstBuffer, offset, rowPitch * dstExtent.height);

    VkOffset3D srcOffset3D = { srcOffset.x, srcOffset.y, 0 };
    VkExtent3D srcExtent3D = { srcExtent.width, srcExtent.height, 1 };

    m_cmd->record([dst, rowPitch, cSrc = srcImage.ptr(), srcSubresource,
      srcOffset3D, srcExtent3D, format] (GlState& state) {
      state.copyImageToBuffer(dst, rowPitch, rowPitch * srcExtent3D.height, cSrc,
        srcSubresource, srcOffset3D, srcExtent3D, format);
    });
  }


  void DxvkContext::copyPackedBufferToDepthStencilImage(
    const Rc<DxvkImage>&      dstImage,
          VkImageSubresourceLayers dstSubresource,
          VkOffset2D          dstOffset,
          VkExtent2D          dstExtent,
    const Rc<DxvkBuffer>&     srcBuffer,
          VkDeviceSize        srcBufferOffset,
          VkOffset2D          srcOffset,
          VkExtent2D          srcExtent,
          VkFormat            format) {
    m_cmd->trackResource(dstImage, DxvkAccess::Write);
    m_cmd->trackResource(srcBuffer, DxvkAccess::Read);

    const DxvkFormatInfo* formatInfo = imageFormatInfo(format);
    VkDeviceSize rowPitch = srcExtent.width * formatInfo->elementSize;
    VkDeviceSize offset = srcBufferOffset + (srcOffset.y * srcExtent.width + srcOffset.x) * formatInfo->elementSize;
    GlBufferRange src = getRange(srcBuffer, offset, rowPitch * dstExtent.height);

    VkOffset3D dstOffset3D = { dstOffset.x, dstOffset.y, 0 };
    VkExtent3D dstExtent3D = { dstExtent.width, dstExtent.height, 1 };

    m_cmd->record([cDst = dstImage.ptr(), dstSubresource, dstOffset3D, dstExtent3D,
      src, rowPitch, format] (GlState& state) {
      state.copyBufferToImage(cDst, dstSubresource, dstOffset3D, dstExtent3D,
        src, rowPitch, rowPitch * dstExtent3D.height, format);
    });
  }


  void DxvkContext::discardBuffer(const Rc<DxvkBuffer>& buffer) {
  }


  void DxvkContext::discardImageView(const Rc<DxvkImageView>& imageView, VkImageAspectFlags discardAspects) {

  }


  void DxvkContext::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    flushUses();

    m_cmd->record([x, y, z] (GlState& state) {
      state.dispatch(x, y, z);
    });

    m_cmd->addStatCtr(DxvkStatCounter::CmdDispatchCalls, 1);
  }


  void DxvkContext::dispatchIndirect(VkDeviceSize offset) {
    flushUses();

    m_cmd->record([offset] (GlState& state) {
      state.dispatchIndirect(offset);
    });

    m_cmd->addStatCtr(DxvkStatCounter::CmdDispatchCalls, 1);
  }


  void DxvkContext::draw(
          uint32_t            vertexCount,
          uint32_t            instanceCount,
          uint32_t            firstVertex,
          uint32_t            firstInstance) {
    m_cmd->addStatCtr(DxvkStatCounter::CmdDrawCalls, 1);
    flushUses();
    updateXfbStrides();

    m_cmd->record([vertexCount, instanceCount, firstVertex, firstInstance] (GlState& state) {
      state.draw(vertexCount, instanceCount, firstVertex, firstInstance);
    });
  }


  void DxvkContext::drawIndexed(
          uint32_t            indexCount,
          uint32_t            instanceCount,
          uint32_t            firstIndex,
          uint32_t            vertexOffset,
          uint32_t            firstInstance) {
    m_cmd->addStatCtr(DxvkStatCounter::CmdDrawCalls, 1);
    flushUses();
    updateXfbStrides();

    m_cmd->record([indexCount, instanceCount, firstIndex, vertexOffset, firstInstance] (GlState& state) {
      state.drawIndexed(indexCount, instanceCount, firstIndex, int32_t(vertexOffset), firstInstance);
    });
  }


  void DxvkContext::drawIndirect(VkDeviceSize offset, uint32_t count, uint32_t stride) {
    m_cmd->addStatCtr(DxvkStatCounter::CmdDrawCalls, 1);
    flushUses();
    updateXfbStrides();

    m_cmd->record([offset, count, stride] (GlState& state) {
      state.drawIndirect(false, offset, count, stride, nullptr, 0);
    });
  }


  void DxvkContext::drawIndirectCount(VkDeviceSize offset, VkDeviceSize countOffset, uint32_t maxCount, uint32_t stride) {
    m_cmd->addStatCtr(DxvkStatCounter::CmdDrawCalls, 1);
    flushUses();
    updateXfbStrides();

    m_cmd->record([offset, countOffset, maxCount, stride] (GlState& state) {
      state.drawIndirect(false, offset, maxCount, stride, &state.cntBuffer, countOffset);
    });
  }


  void DxvkContext::drawIndexedIndirect(VkDeviceSize offset, uint32_t count, uint32_t stride) {
    m_cmd->addStatCtr(DxvkStatCounter::CmdDrawCalls, 1);
    flushUses();
    updateXfbStrides();

    m_cmd->record([offset, count, stride] (GlState& state) {
      state.drawIndirect(true, offset, count, stride, nullptr, 0);
    });
  }


  void DxvkContext::drawIndexedIndirectCount(VkDeviceSize offset, VkDeviceSize countOffset, uint32_t maxCount, uint32_t stride) {
    m_cmd->addStatCtr(DxvkStatCounter::CmdDrawCalls, 1);
    flushUses();
    updateXfbStrides();

    m_cmd->record([offset, countOffset, maxCount, stride] (GlState& state) {
      state.drawIndirect(true, offset, maxCount, stride, &state.cntBuffer, countOffset);
    });
  }


  void DxvkContext::drawIndirectXfb(const DxvkBufferSlice& counterBuffer, uint32_t counterDivisor, uint32_t counterBias) {
    m_cmd->addStatCtr(DxvkStatCounter::CmdDrawCalls, 1);
    flushUses();
    updateXfbStrides();

    m_cmd->trackResource(counterBuffer.buffer(), DxvkAccess::Read);

    m_cmd->record([counter = getRange(counterBuffer), counterDivisor, counterBias] (GlState& state) {
      state.drawAuto(counter, counterDivisor, counterBias);
    });
  }


  void DxvkContext::emitRenderTargetReadbackBarrier() {
    m_cmd->record([] (GlState& state) {
      state.textureBarrier();
    });
  }


  void DxvkContext::generateMipmaps(const Rc<DxvkImageView>& imageView, VkFilter filter) {
    m_cmd->trackResource(imageView->image(), DxvkAccess::Write);
    m_cmd->trackObject(imageView);

    m_cmd->record([cView = imageView.ptr()] (GlState& state) {
      state.generateMipmaps(cView);
    });
  }


  void DxvkContext::initBuffer(const Rc<DxvkBuffer>& buffer) {
    if (buffer->storageMode() == GlBufferStorage::Mode::DeviceLocal)
      clearBuffer(buffer, 0, align(buffer->info().size, 4), 0u);
  }


  void DxvkContext::initImage(
    const Rc<DxvkImage>&      image,
    const VkImageSubresourceRange& subresources,
          VkImageLayout       initialLayout) {
    image->setLayout(image->info().layout);
  }


  void DxvkContext::invalidateBuffer(const Rc<DxvkBuffer>& buffer, const DxvkBufferSliceHandle& slice) {
    DxvkBufferSliceHandle prevSlice = buffer->rename(slice);
    m_cmd->freeBufferSlice(buffer, prevSlice);

    // Bindings still point at the old slice.
    for (uint32_t i = 0; i < m_bufferSlotsUsed; i++) {
      if (m_buffers[i].slice.buffer() == buffer)
        emitBufferBinding(i);

      if (m_views[i].bufferView != nullptr && m_views[i].bufferView->buffer() == buffer)
        emitViewBinding(i, false);
    }

    for (uint32_t i = 0; i < m_vertexBindingsUsed; i++) {
      if (m_vertexBuffers[i].slice.buffer() == buffer)
        emitVertexBinding(i);
    }

    if (m_indexBuffer.slice.buffer() == buffer)
      emitIndexBinding();

    if (m_argBuffer.slice.buffer() == buffer || m_cntBuffer.slice.buffer() == buffer)
      emitDrawBufferBinding();

    for (uint32_t i = 0; i < MaxNumXfbBuffers; i++) {
      if (m_xfbBuffers[i].slice.buffer() == buffer || m_xfbCounters[i].slice.buffer() == buffer)
        emitXfbBinding(i);
    }
  }


  void DxvkContext::pushConstants(uint32_t offset, uint32_t size, const void* data) {
    if (offset + size > MaxPushConstantSize)
      return;

    std::memcpy(&m_pushData[offset], data, size);

    std::array<char, MaxPushConstantSize> copy;
    std::memcpy(copy.data(), data, size);

    m_cmd->record([offset, size, copy] (GlState& state) {
      state.setPushData(offset, size, copy.data());
    });
  }


  void DxvkContext::resolveImage(
    const Rc<DxvkImage>&      dstImage,
    const Rc<DxvkImage>&      srcImage,
    const VkImageResolve&     region,
          VkFormat            format) {
    m_cmd->trackResource(dstImage, DxvkAccess::Write);
    m_cmd->trackResource(srcImage, DxvkAccess::Read);

    m_cmd->record([cDst = dstImage.ptr(), cSrc = srcImage.ptr(), region, format] (GlState& state) {
      state.resolveImage(cDst, cSrc, region, region.srcSubresource.aspectMask, format);
    });
  }


  void DxvkContext::resolveDepthStencilImage(
    const Rc<DxvkImage>&      dstImage,
    const Rc<DxvkImage>&      srcImage,
    const VkImageResolve&     region,
          VkResolveModeFlagBitsKHR  depthMode,
          VkResolveModeFlagBitsKHR  stencilMode) {
    // GL resolves depth by picking a sample, close enough to sample zero.
    resolveImage(dstImage, srcImage, region, dstImage->info().format);
  }


  void DxvkContext::transformImage(
    const Rc<DxvkImage>&      dstImage,
    const VkImageSubresourceRange& dstSubresources,
          VkImageLayout       srcLayout,
          VkImageLayout       dstLayout) {

  }


  void DxvkContext::updateDepthStencilImage(
    const Rc<DxvkImage>&      image,
    const VkImageSubresourceLayers& subresources,
          VkOffset2D          imageOffset,
          VkExtent2D          imageExtent,
    const void*               data,
          VkDeviceSize        pitchPerRow,
          VkDeviceSize        pitchPerLayer,
          VkFormat            format) {
    m_cmd->trackResource(image, DxvkAccess::Write);

    if (pitchPerLayer < pitchPerRow * imageExtent.height)
      pitchPerLayer = pitchPerRow * imageExtent.height;

    VkDeviceSize size = pitchPerLayer * (std::max(subresources.layerCount, 1u) - 1)
                      + pitchPerRow * imageExtent.height;

    Rc<GlBufferStorage> staging = new GlBufferStorage(m_device.ptr(),
      GlBufferStorage::Mode::SystemMemory, size, 0);
    std::memcpy(staging->mapPtr(0), data, size_t(size));

    GlBufferRange src;
    src.storage = staging.ptr();
    src.length = size;

    VkOffset3D offset = { imageOffset.x, imageOffset.y, 0 };
    VkExtent3D extent = { imageExtent.width, imageExtent.height, 1 };

    m_cmd->record([cImage = image.ptr(), subresources, offset, extent, staging, src,
      pitchPerRow, pitchPerLayer, format] (GlState& state) {
      state.copyBufferToImage(cImage, subresources, offset, extent,
        src, pitchPerRow, pitchPerLayer, format);
    });
  }


  void DxvkContext::updateBuffer(
    const Rc<DxvkBuffer>&     buffer,
          VkDeviceSize        offset,
          VkDeviceSize        size,
    const void*               data) {
    m_cmd->trackResource(buffer, DxvkAccess::Write);

    GlBufferRange dst = getRange(buffer, offset, size);

    auto copy = std::make_shared<std::vector<char>>(size_t(size));
    std::memcpy(copy->data(), data, size_t(size));

    m_cmd->record([dst, copy] (GlState& state) {
      state.updateBuffer(dst, copy->data());
    });
  }


  void DxvkContext::uploadBuffer(const Rc<DxvkBuffer>& buffer, const void* data) {
    updateBuffer(buffer, 0, buffer->info().size, data);
  }


  void DxvkContext::uploadImage(
    const Rc<DxvkImage>&      image,
    const VkImageSubresourceLayers& subresources,
    const void*               data,
          VkDeviceSize        pitchPerRow,
          VkDeviceSize        pitchPerLayer) {
    m_cmd->trackResource(image, DxvkAccess::Write);

    // The rows of each plane follow the rows of the one before,
    // with the same pitch, same as on Vulkan
    if (image->isMultiPlane()) {
      const char* layerData = reinterpret_cast<const char*>(data);

      for (uint32_t i = 0; i < subresources.layerCount; i++) {
        const char* planeData = layerData;

        for (auto aspects = subresources.aspectMask; aspects; ) {
          VkImageAspectFlags aspect = vk::getNextAspect(aspects);
          Rc<DxvkImage> plane = image->plane(aspect);

          VkImageSubresourceLayers layer = { VK_IMAGE_ASPECT_COLOR_BIT,
            subresources.mipLevel, subresources.baseArrayLayer + i, 1 };

          uploadImage(plane, layer, planeData, pitchPerRow, 0);
          planeData += plane->mipLevelExtent(subresources.mipLevel).height * pitchPerRow;
        }

        layerData += pitchPerLayer;
      }

      return;
    }

    VkExtent3D extent = image->mipLevelExtent(subresources.mipLevel);

    // 2D uploads usually come with a layer pitch of 0
    const DxvkFormatInfo* formatInfo = image->formatInfo();
    VkDeviceSize rows = (extent.height + formatInfo->blockSize.height - 1) / formatInfo->blockSize.height;
    VkDeviceSize layers = std::max(extent.depth, std::max(subresources.layerCount, 1u));

    if (pitchPerLayer < pitchPerRow * rows)
      pitchPerLayer = pitchPerRow * rows;

    VkDeviceSize size = pitchPerLayer * (layers - 1) + pitchPerRow * rows;

    Rc<GlBufferStorage> staging = new GlBufferStorage(m_device.ptr(),
      GlBufferStorage::Mode::SystemMemory, size, 0);
    std::memcpy(staging->mapPtr(0), data, size_t(size));

    GlBufferRange src;
    src.storage = staging.ptr();
    src.offset = 0;
    src.length = size;

    VkFormat format = image->info().format;

    m_cmd->record([cImage = image.ptr(), subresources, extent, staging, src,
      pitchPerRow, pitchPerLayer, format] (GlState& state) {
      state.copyBufferToImage(cImage, subresources, VkOffset3D { 0, 0, 0 }, extent,
        src, pitchPerRow, pitchPerLayer, format);
    });
  }


  void DxvkContext::setViewports(
          uint32_t            viewportCount,
    const VkViewport*         viewports,
    const VkRect2D*           scissorRects) {
    viewportCount = std::min(viewportCount, uint32_t(MaxNumViewports));

    m_viewportCount = viewportCount;

    for (uint32_t i = 0; i < viewportCount; i++) {
      m_viewports[i] = viewports[i];
      m_scissors[i]  = scissorRects[i];
    }

    std::array<VkViewport, MaxNumViewports> vp;
    std::array<VkRect2D, MaxNumViewports> sc;
    std::copy(m_viewports, m_viewports + MaxNumViewports, vp.begin());
    std::copy(m_scissors, m_scissors + MaxNumViewports, sc.begin());

    m_cmd->record([viewportCount, vp, sc] (GlState& state) {
      state.viewportCount = viewportCount;
      std::copy(vp.begin(), vp.end(), state.viewports);
      std::copy(sc.begin(), sc.end(), state.scissors);
      state.dirty.set(GlDirtyFlag::Viewport);
    });
  }


  void DxvkContext::setBlendConstants(DxvkBlendConstants blendConstants) {
    m_blendConstants = blendConstants;

    m_cmd->record([blendConstants] (GlState& state) {
      state.blendConstants = blendConstants;
      state.dirty.set(GlDirtyFlag::BlendConstants);
    });
  }


  void DxvkContext::setDepthBias(DxvkDepthBias depthBias) {
    m_depthBias = depthBias;

    m_cmd->record([depthBias] (GlState& state) {
      state.depthBias = depthBias;
      state.dirty.set(GlDirtyFlag::DepthBias);
    });
  }


  void DxvkContext::setDepthBounds(DxvkDepthBounds depthBounds) {
    // No depth bounds on GL without EXT_depth_bounds_test, only a
    // few game workarounds use it.
  }


  void DxvkContext::setStencilReference(uint32_t reference) {
    m_stencilRef = reference;

    m_cmd->record([reference] (GlState& state) {
      state.stencilRef = reference;
      state.dirty.set(GlDirtyFlag::StencilRef);
    });
  }


  void DxvkContext::setInputAssemblyState(const DxvkInputAssemblyState& ia) {
    m_ia = ia;

    m_cmd->record([ia] (GlState& state) {
      state.ia = ia;
    });
  }


  void DxvkContext::setInputLayout(
          uint32_t             attributeCount,
    const DxvkVertexAttribute* attributes,
          uint32_t             bindingCount,
    const DxvkVertexBinding*   bindings) {
    m_attributeCount = std::min(attributeCount, uint32_t(MaxNumVertexAttributes));
    m_bindingCount   = std::min(bindingCount, uint32_t(MaxNumVertexBindings));

    for (uint32_t i = 0; i < m_attributeCount; i++)
      m_attributes[i] = attributes[i];

    for (uint32_t i = 0; i < m_bindingCount; i++)
      m_bindings[i] = bindings[i];

    std::array<DxvkVertexAttribute, MaxNumVertexAttributes> attrs;
    std::array<DxvkVertexBinding, MaxNumVertexBindings> binds;
    std::copy(m_attributes, m_attributes + MaxNumVertexAttributes, attrs.begin());
    std::copy(m_bindings, m_bindings + MaxNumVertexBindings, binds.begin());

    m_cmd->record([attrCount = m_attributeCount, bindCount = m_bindingCount, attrs, binds] (GlState& state) {
      state.attributeCount = attrCount;
      state.bindingCount = bindCount;
      std::copy(attrs.begin(), attrs.end(), state.attributes);
      std::copy(binds.begin(), binds.end(), state.bindings);

      // Inputs without an attribute read zero, that is part of the program key.
      state.dirty.set(GlDirtyFlag::VertexInput, GlDirtyFlag::Program);
    });
  }


  void DxvkContext::setRasterizerState(const DxvkRasterizerState& rs) {
    m_rs = rs;

    m_cmd->record([rs] (GlState& state) {
      state.rs = rs;
      state.dirty.set(GlDirtyFlag::Rasterizer, GlDirtyFlag::DepthBias, GlDirtyFlag::Program);
    });
  }


  void DxvkContext::setMultisampleState(const DxvkMultisampleState& ms) {
    m_ms = ms;

    m_cmd->record([ms] (GlState& state) {
      state.ms = ms;
      state.dirty.set(GlDirtyFlag::Multisample);
    });
  }


  void DxvkContext::setDepthStencilState(const DxvkDepthStencilState& ds) {
    m_ds = ds;

    m_cmd->record([ds] (GlState& state) {
      state.ds = ds;
      state.dirty.set(GlDirtyFlag::DepthStencil);
    });
  }


  void DxvkContext::setLogicOpState(const DxvkLogicOpState& lo) {
    m_lo = lo;

    m_cmd->record([lo] (GlState& state) {
      state.lo = lo;
      state.dirty.set(GlDirtyFlag::LogicOp);
    });
  }


  void DxvkContext::setBlendMode(uint32_t attachment, const DxvkBlendMode& blendMode) {
    if (attachment >= MaxNumRenderTargets)
      return;

    m_blend[attachment] = blendMode;

    m_cmd->record([attachment, blendMode] (GlState& state) {
      state.blend[attachment] = blendMode;

      state.dirty.set(GlDirtyFlag::Blend);
      if (attachment == 0)
        state.dirty.set(GlDirtyFlag::Program);
    });
  }


  void DxvkContext::setSpecConstant(VkPipelineBindPoint pipeline, uint32_t index, uint32_t value) {
    if (index >= MaxNumSpecConstants)
      return;

    uint32_t idx = pipeline == VK_PIPELINE_BIND_POINT_COMPUTE ? 1 : 0;

    if (m_specConstants[idx][index] == value)
      return;

    m_specConstants[idx][index] = value;

    m_cmd->record([idx, index, value] (GlState& state) {
      state.specConstants[idx][index] = value;
      state.dirty.set(GlDirtyFlag::Program);
    });
  }


  void DxvkContext::setBarrierControl(DxvkBarrierControlFlags control) {

  }


  void DxvkContext::signalGpuEvent(const Rc<DxvkGpuEvent>& event) {
    event->reset();
    m_cmd->trackGpuEvent(event);
  }


  void DxvkContext::writeTimestamp(const Rc<DxvkGpuQuery>& query) {
    uint64_t revision = query->begin();
    m_cmd->trackQuery(query);

    m_cmd->record([cQuery = query.ptr(), revision] (GlState& state) {
      cQuery->timestampGl(revision);
    });
  }


  void DxvkContext::signal(const Rc<sync::Signal>& signal, uint64_t value) {
    m_cmd->queueSignal(signal, value);
  }


  void DxvkContext::signalFence(const Rc<DxvkFence>& fence, uint64_t value) {
    m_cmd->queueFenceSignal(fence, value);
  }


  void DxvkContext::waitFence(const Rc<DxvkFence>& fence, uint64_t value) {
    // One queue per device, earlier signals are already ordered before
    // anything we submit from here on.
  }


  void DxvkContext::launchCuKernelNVX(
    const VkCuLaunchInfoNVX&  nvxLaunchInfo,
    const std::vector<std::pair<Rc<DxvkBuffer>, DxvkAccessFlags>>& buffers,
    const std::vector<std::pair<Rc<DxvkImage>, DxvkAccessFlags>>& images) {
    static bool s_warned = false;

    if (!std::exchange(s_warned, true))
      Logger::warn("GL: CUDA kernels not supported");
  }


  void DxvkContext::beginDebugLabel(VkDebugUtilsLabelEXT *label) {

  }


  void DxvkContext::endDebugLabel() {

  }


  void DxvkContext::insertDebugLabel(VkDebugUtilsLabelEXT *label) {

  }


  void DxvkContext::prepareBufferRead(const Rc<DxvkBuffer>& buffer) {

  }

}

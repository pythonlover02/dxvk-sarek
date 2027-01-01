#include <cstring>

#include "dxgl_adapter.h"
#include "dxgl_device.h"
#include "dxgl_format.h"

namespace dxvk {

  std::atomic<bool> DxvkAdapter::s_degraded = { false };

  DxvkAdapter::DxvkAdapter(const gl::Functions& gl)
  : m_gl(gl) {
    initDeviceInfo();
    initDeviceFeatures();
  }


  DxvkAdapter::~DxvkAdapter() {

  }


  void DxvkAdapter::initDeviceInfo() {
    auto& props = m_deviceInfo.core.properties;

    uint32_t vendorId = m_gl.pciVendorId;

    if (!vendorId) {
      std::string vendor = m_gl.vendor + " " + m_gl.renderer;

      if (vendor.find("NVIDIA") != std::string::npos || vendor.find("nouveau") != std::string::npos)
        vendorId = uint32_t(DxvkGpuVendor::Nvidia);
      else if (vendor.find("AMD") != std::string::npos || vendor.find("ATI") != std::string::npos
            || vendor.find("Radeon") != std::string::npos)
        vendorId = uint32_t(DxvkGpuVendor::Amd);
      else if (vendor.find("Intel") != std::string::npos)
        vendorId = uint32_t(DxvkGpuVendor::Intel);
    }

    // Put the GL version here so device info shows it.
    props.apiVersion    = VK_MAKE_VERSION(m_gl.versionMajor, m_gl.versionMinor, 0);
    props.driverVersion = 0;
    props.vendorID      = vendorId;
    props.deviceID      = m_gl.pciDeviceId;
    props.deviceType    = vendorId == uint32_t(DxvkGpuVendor::Intel)
      ? VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
      : VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;

    std::strncpy(props.deviceName, m_gl.renderer.c_str(), VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1);

    auto& limits = props.limits;
    limits.maxImageDimension1D            = uint32_t(m_gl.maxTextureSize);
    limits.maxImageDimension2D            = uint32_t(m_gl.maxTextureSize);
    limits.maxImageDimension3D            = uint32_t(m_gl.max3DTextureSize);
    limits.maxImageDimensionCube          = uint32_t(m_gl.maxCubeMapSize);
    limits.maxImageArrayLayers            = uint32_t(m_gl.maxArrayLayers);
    limits.maxTexelBufferElements         = uint32_t(m_gl.maxTexelBufferSize);
    limits.maxUniformBufferRange          = uint32_t(std::max(m_gl.maxUniformBlockSize, 16384));
    limits.maxStorageBufferRange          = uint32_t(std::min<int64_t>(m_gl.maxStorageBlockSize, 0xffffffffll));
    limits.maxPushConstantsSize           = MaxPushConstantSize;
    limits.maxMemoryAllocationCount       = ~0u;
    limits.maxSamplerAllocationCount      = ~0u;
    limits.bufferImageGranularity         = 1;
    limits.maxBoundDescriptorSets         = 1;

    // Units are per stage in GL, descriptor sets do not exist, so the
    // set limits are the totals over all stages
    limits.maxPerStageDescriptorSamplers  = uint32_t(m_gl.maxStageTextureUnits);
    limits.maxPerStageDescriptorSampledImages = uint32_t(m_gl.maxStageTextureUnits);
    limits.maxPerStageDescriptorUniformBuffers = uint32_t(m_gl.maxStageUniformBlocks);
    limits.maxPerStageDescriptorStorageBuffers = uint32_t(m_gl.maxStageStorageBlocks);
    limits.maxPerStageDescriptorStorageImages  = uint32_t(m_gl.maxStageImageUniforms);
    limits.maxPerStageResources           = uint32_t(m_gl.maxStageTextureUnits + m_gl.maxStageUniformBlocks
                                          + m_gl.maxStageStorageBlocks + m_gl.maxStageImageUniforms);
    limits.maxDescriptorSetSamplers       = uint32_t(m_gl.maxTextureUnits);
    limits.maxDescriptorSetSampledImages  = uint32_t(m_gl.maxTextureUnits);
    limits.maxDescriptorSetUniformBuffers = uint32_t(m_gl.maxCombinedUniformBlocks);
    limits.maxDescriptorSetStorageBuffers = uint32_t(m_gl.maxStorageBufferBindings);
    limits.maxDescriptorSetStorageImages  = uint32_t(m_gl.maxImageUnits);
    limits.maxVertexInputAttributes       = uint32_t(std::min(m_gl.maxVertexAttribs, 32));
    limits.maxVertexInputBindings         = uint32_t(std::min(m_gl.maxVertexAttribs, 32));
    limits.maxVertexInputAttributeOffset  = 2047;
    limits.maxVertexInputBindingStride    = 2048;
    limits.maxVertexOutputComponents      = uint32_t(m_gl.maxVertexOutputs);
    limits.maxTessellationPatchSize       = uint32_t(m_gl.maxPatchVertices);
    limits.maxTessellationControlPerVertexInputComponents  = uint32_t(m_gl.maxTessControlInputs);
    limits.maxTessellationControlPerVertexOutputComponents = uint32_t(m_gl.maxTessControlOutputs);
    limits.maxTessellationControlPerPatchOutputComponents  = uint32_t(m_gl.maxTessPatchOutputs);
    limits.maxTessellationControlTotalOutputComponents     = uint32_t(m_gl.maxTessControlTotalOutputs);
    limits.maxTessellationEvaluationInputComponents        = uint32_t(m_gl.maxTessEvalInputs);
    limits.maxTessellationEvaluationOutputComponents       = uint32_t(m_gl.maxTessEvalOutputs);
    limits.maxGeometryShaderInvocations   = uint32_t(m_gl.maxGeometryInvocations);
    limits.maxGeometryInputComponents     = uint32_t(m_gl.maxGeometryInputs);
    limits.maxGeometryOutputComponents    = uint32_t(m_gl.maxGeometryOutputs);
    limits.maxGeometryTotalOutputComponents = uint32_t(m_gl.maxGeometryTotalOutputs);
    limits.maxFragmentInputComponents     = uint32_t(m_gl.maxFragmentInputs);
    limits.maxFragmentOutputAttachments   = uint32_t(std::max(m_gl.maxDrawBuffers, 1));
    limits.maxColorAttachments            = uint32_t(std::max(m_gl.maxDrawBuffers, 1));
    limits.maxFragmentDualSrcAttachments  = uint32_t(m_gl.maxDualSourceBuffers);
    limits.maxFragmentCombinedOutputResources = limits.maxColorAttachments
                                          + uint32_t(m_gl.maxStageStorageBlocks + m_gl.maxStageImageUniforms);
    limits.maxDrawIndexedIndexValue       = uint32_t(std::min<int64_t>(m_gl.maxElementIndex, 0xffffffffll));
    limits.maxDrawIndirectCount           = m_gl.features.multiDrawIndirect ? ~0u : 1u;
    limits.maxSamplerLodBias              = m_gl.maxLodBias;
    limits.maxSamplerAnisotropy           = m_gl.maxAnisotropy;
    limits.maxViewports                   = uint32_t(std::clamp(m_gl.maxViewports, 1, 16));
    limits.maxViewportDimensions[0]       = uint32_t(m_gl.maxTextureSize);
    limits.maxViewportDimensions[1]       = uint32_t(m_gl.maxTextureSize);
    limits.viewportBoundsRange[0]         = -2.0f * float(m_gl.maxTextureSize);
    limits.viewportBoundsRange[1]         =  2.0f * float(m_gl.maxTextureSize);
    limits.minUniformBufferOffsetAlignment = VkDeviceSize(m_gl.uboAlignment);
    limits.minStorageBufferOffsetAlignment = VkDeviceSize(m_gl.ssboAlignment);
    limits.minTexelBufferOffsetAlignment  = VkDeviceSize(m_gl.tboAlignment);
    limits.minTexelOffset                 = m_gl.texelOffset[0];
    limits.maxTexelOffset                 = uint32_t(m_gl.texelOffset[1]);
    limits.minTexelGatherOffset           = m_gl.gatherOffset[0];
    limits.maxTexelGatherOffset           = uint32_t(m_gl.gatherOffset[1]);
    limits.minInterpolationOffset         = m_gl.interpolationOffset[0];
    limits.maxInterpolationOffset         = m_gl.interpolationOffset[1];
    limits.subPixelInterpolationOffsetBits = uint32_t(m_gl.interpolationOffsetBits);
    limits.subPixelPrecisionBits          = uint32_t(m_gl.subpixelBits);
    limits.minMemoryMapAlignment          = 64;
    limits.optimalBufferCopyOffsetAlignment = 4;
    limits.optimalBufferCopyRowPitchAlignment = 4;
    limits.nonCoherentAtomSize            = 64;
    limits.maxFramebufferWidth            = uint32_t(m_gl.maxTextureSize);
    limits.maxFramebufferHeight           = uint32_t(m_gl.maxTextureSize);
    limits.maxFramebufferLayers           = m_gl.features.geometryShader ? 2048 : 1;
    limits.maxClipDistances               = uint32_t(std::min(m_gl.maxClipDistances, 8));
    limits.maxCullDistances               = uint32_t(std::min(m_gl.maxCullDistances, 8));
    limits.maxCombinedClipAndCullDistances = m_gl.maxCombinedClipCull
      ? uint32_t(std::min(m_gl.maxCombinedClipCull, 8))
      : limits.maxClipDistances;
    limits.pointSizeRange[0]              = m_gl.pointSizeRange[0];
    limits.pointSizeRange[1]              = m_gl.pointSizeRange[1];
    limits.pointSizeGranularity           = m_gl.pointSizeGranularity;

    // Wide lines are not part of the core profile
    limits.lineWidthRange[0]              = 1.0f;
    limits.lineWidthRange[1]              = 1.0f;
    limits.maxSampleMaskWords             = uint32_t(m_gl.maxSampleMaskWords);
    limits.timestampComputeAndGraphics    = m_gl.features.timerQuery;
    limits.timestampPeriod                = 1.0f;
    limits.maxGeometryOutputVertices      = uint32_t(m_gl.maxGeometryOutputVertices);
    limits.maxTessellationGenerationLevel = uint32_t(m_gl.maxTessGenLevel);
    limits.maxComputeSharedMemorySize     = uint32_t(m_gl.maxComputeSharedMemory);
    limits.maxComputeWorkGroupInvocations = uint32_t(m_gl.maxComputeInvocations);

    for (uint32_t i = 0; i < 3; i++) {
      limits.maxComputeWorkGroupSize[i]  = uint32_t(m_gl.maxComputeWorkGroupSize[i]);
      limits.maxComputeWorkGroupCount[i] = uint32_t(m_gl.maxComputeWorkGroupCount[i]);
    }

    m_deviceInfo.extTransformFeedback.maxTransformFeedbackStreams = m_gl.features.transformFeedback3 ? 4 : 1;
    m_deviceInfo.extTransformFeedback.maxTransformFeedbackBuffers = uint32_t(std::min(m_gl.maxXfbBuffers, 4));
    m_deviceInfo.extTransformFeedback.maxTransformFeedbackBufferSize = ~0ull;
    m_deviceInfo.extTransformFeedback.maxTransformFeedbackStreamDataSize = uint32_t(m_gl.maxXfbComponents) * 4;
    m_deviceInfo.extTransformFeedback.maxTransformFeedbackBufferDataSize = uint32_t(m_gl.maxXfbComponents) * 4;
    m_deviceInfo.extTransformFeedback.maxTransformFeedbackBufferDataStride = uint32_t(m_gl.maxXfbComponents) * 4;
    m_deviceInfo.extTransformFeedback.transformFeedbackQueries = m_gl.features.transformFeedback;
    m_deviceInfo.extTransformFeedback.transformFeedbackStreamsLinesTriangles = m_gl.features.transformFeedback3;
    m_deviceInfo.extTransformFeedback.transformFeedbackRasterizationStreamSelect = m_gl.features.transformFeedback3;
    m_deviceInfo.extTransformFeedback.transformFeedbackDraw = m_gl.features.transformFeedback3;

    // GL has no limit on either
    m_deviceInfo.extVertexAttributeDivisor.maxVertexAttribDivisor = ~0u;
    m_deviceInfo.extCustomBorderColor.maxCustomBorderColorSamplers = ~0u;

    VkSampleCountFlags samples = VkSampleCountFlags(m_gl.sampleCountMask)
      & (VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_2_BIT | VK_SAMPLE_COUNT_4_BIT | VK_SAMPLE_COUNT_8_BIT);

    limits.framebufferColorSampleCounts   = samples;
    limits.framebufferDepthSampleCounts   = samples;
    limits.framebufferStencilSampleCounts = samples;
    limits.framebufferNoAttachmentsSampleCounts = samples;
    limits.sampledImageColorSampleCounts  = m_gl.features.textureMultisample ? samples : VK_SAMPLE_COUNT_1_BIT;
    limits.sampledImageDepthSampleCounts  = limits.sampledImageColorSampleCounts;
    limits.sampledImageStencilSampleCounts = limits.sampledImageColorSampleCounts;
    limits.storageImageSampleCounts       = VK_SAMPLE_COUNT_1_BIT;
    limits.sampledImageIntegerSampleCounts = limits.sampledImageColorSampleCounts
      & ((VkSampleCountFlags(std::max(m_gl.maxIntegerSamples, 1)) << 1) - 1);

    m_deviceInfo.core.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
  }


  void DxvkAdapter::initDeviceFeatures() {
    auto& f = m_deviceFeatures.core.features;
    const gl::Features& gf = m_gl.features;
    bool main = m_gl.mode == gl::Mode::Main;

    // Only report what GL can actually back, so the frontend
    // stays away from paths that need the rest.
    f.fullDrawIndexUint32         = VK_TRUE;
    f.independentBlend            = gf.drawBuffersBlend;
    f.dualSrcBlend                = gf.dualSourceBlend;
    f.logicOp                     = VK_TRUE;
    f.depthClamp                  = gf.depthClamp;
    f.depthBiasClamp              = gf.polygonOffsetClamp;
    f.fillModeNonSolid            = VK_TRUE;
    f.samplerAnisotropy           = gf.anisotropicFilter;
    f.textureCompressionBC        = gf.textureCompressionS3tc;
    f.occlusionQueryPrecise       = VK_TRUE;
    f.shaderClipDistance          = VK_TRUE;
    f.largePoints                 = VK_TRUE;
    f.geometryShader              = gf.geometryShader;
    f.tessellationShader          = gf.tessellation;
    f.vertexPipelineStoresAndAtomics = gf.imageLoadStore && gf.storageBuffer;
    f.fragmentStoresAndAtomics    = gf.imageLoadStore;
    f.shaderStorageImageWriteWithoutFormat = gf.imageLoadStore;
    f.shaderStorageImageReadWithoutFormat = gf.imageLoadStore;
    f.robustBufferAccess          = VK_FALSE;
    f.sampleRateShading           = gf.sampleShading;
    f.alphaToOne                  = VK_TRUE;
    f.depthBounds                 = VK_FALSE;
    f.multiViewport               = gf.viewportArray;
    f.imageCubeArray              = gf.cubeMapArray;
    f.shaderCullDistance          = gf.cullDistance;
    f.shaderImageGatherExtended   = gf.gpuShader5;
    f.multiDrawIndirect           = gf.multiDrawIndirect;
    f.drawIndirectFirstInstance   = gf.baseInstance;
    f.variableMultisampleRate     = main;
    f.shaderStorageImageExtendedFormats = gf.imageLoadStore;
    f.pipelineStatisticsQuery     = gf.pipelineStatistics;

    m_deviceFeatures.extTransformFeedback.transformFeedback = gf.transformFeedback;
    m_deviceFeatures.extTransformFeedback.geometryStreams   = gf.transformFeedback3;

    m_deviceFeatures.core.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;

    m_deviceFeatures.extDepthClipEnable.depthClipEnable = gf.depthClamp;
    m_deviceFeatures.extVertexAttributeDivisor.vertexAttributeInstanceRateDivisor = gf.instancedArrays;
    m_deviceFeatures.extVertexAttributeDivisor.vertexAttributeInstanceRateZeroDivisor = gf.instancedArrays;
    m_deviceFeatures.extNonSeamlessCubeMap.nonSeamlessCubeMap = gf.seamlessCubeMapPerTexture;
    m_deviceFeatures.extShaderDemoteToHelperInvocation.shaderDemoteToHelperInvocation = gf.demoteToHelperInvocation;
    m_deviceFeatures.extCustomBorderColor.customBorderColors = VK_TRUE;
    m_deviceFeatures.extCustomBorderColor.customBorderColorWithoutFormat = VK_TRUE;
    m_deviceFeatures.ext4444Formats.formatA4R4G4B4 = VK_TRUE;
    m_deviceFeatures.ext4444Formats.formatA4B4G4R4 = VK_FALSE;

    s_degraded = !main || !gf.instancedArrays || !gf.textureCompressionS3tc
      || !gf.timerQuery || !gf.computeShader || !gf.depthClamp;
  }


  bool DxvkAdapter::checkFeatureSupport(const DxvkDeviceFeatures& required) const {
    // Only D3D10 and up ask, and those need a GL that backs feature level 10_0
    return m_gl.d3dFeatureLevel() != 0;
  }


  DxvkAdapterMemoryInfo DxvkAdapter::getMemoryHeapInfo() const {
    DxvkAdapterMemoryInfo info = { };
    info.heapCount = 2;

    info.heaps[0].heapFlags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
    info.heaps[0].memoryBudget = VkDeviceSize(m_gl.videoMemoryMb) << 20;
    info.heaps[0].memoryAllocated = m_heapAlloc[0].load();

    info.heaps[1].heapFlags = 0;
    info.heaps[1].memoryBudget = VkDeviceSize(4096) << 20;
    info.heaps[1].memoryAllocated = m_heapAlloc[1].load();
    return info;
  }


  VkPhysicalDeviceMemoryProperties DxvkAdapter::memoryProperties() const {
    VkPhysicalDeviceMemoryProperties props = { };

    props.memoryHeapCount = 2;
    props.memoryHeaps[0].size  = std::max<VkDeviceSize>(VkDeviceSize(m_gl.videoMemoryMb) << 20, VkDeviceSize(256) << 20);
    props.memoryHeaps[0].flags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
    props.memoryHeaps[1].size  = VkDeviceSize(4096) << 20;
    props.memoryHeaps[1].flags = 0;

    props.memoryTypeCount = 2;
    props.memoryTypes[0].heapIndex = 0;
    props.memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    props.memoryTypes[1].heapIndex = 1;
    props.memoryTypes[1].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    return props;
  }


  VkFormatProperties DxvkAdapter::formatProperties(VkFormat format) const {
    VkFormatProperties result = { };

    // Multi-plane images are one texture per plane, they can be
    // sampled and copied if the planes can. Views of the planes
    // have the other features.
    if (imageFormatInfo(format)->flags.test(DxvkFormatFlag::MultiPlane)) {
      VkFormatFeatureFlags features = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
        | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT
        | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;

      uint32_t planeCount = vk::getPlaneCount(imageFormatInfo(format)->aspectMask);

      for (uint32_t i = 0; i < planeCount; i++) {
        VkFormat plane = gl::planeFormat(format, i);

        if (!plane || !gl::lookupFormat(m_gl, plane).internalFormat)
          features = 0;
        else if (!gl::isFormatFilterable(m_gl, plane))
          features &= ~VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
      }

      result.optimalTilingFeatures = features;
      return result;
    }

    gl::FormatInfo info = gl::lookupFormat(m_gl, format);

    if (info.internalFormat) {
      VkFormatFeatureFlags features = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
        | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT
        | VK_FORMAT_FEATURE_BLIT_SRC_BIT;

      if (gl::isFormatFilterable(m_gl, format))
        features |= VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;

      if (info.depthStencil) {
        features |= VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
      } else if (gl::isFormatRenderable(m_gl, format)) {
        features |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT
                 |  VK_FORMAT_FEATURE_BLIT_DST_BIT;

        // Integer targets cannot blend, same as Vulkan
        bool snorm = info.internalFormat == GL_R8_SNORM  || info.internalFormat == GL_RG8_SNORM
                  || info.internalFormat == GL_RGBA8_SNORM || info.internalFormat == GL_R16_SNORM
                  || info.internalFormat == GL_RG16_SNORM  || info.internalFormat == GL_RGBA16_SNORM;

        if (!info.integer && (!snorm || m_gl.features.blendSnorm))
          features |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT;
      }

      if (gl::isFormatStorage(m_gl, format)) {
        features |= VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;

        // Image atomics work on r32ui and r32i, the formats Vulkan
        // requires them for
        if (format == VK_FORMAT_R32_UINT || format == VK_FORMAT_R32_SINT)
          features |= VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT;
      }

      // GL images have no memory to map, so linear images would hand out
      // null pointers. Without them D3D11 maps textures through buffers.
      result.optimalTilingFeatures = features;
    }

    if (gl::lookupVertexFormat(m_gl, format).size)
      result.bufferFeatures |= VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT;

    if (gl::isFormatTexelBuffer(m_gl, format)) {
      result.bufferFeatures |= VK_FORMAT_FEATURE_UNIFORM_TEXEL_BUFFER_BIT;

      // BGRA buffers go through RGBA8 units, see storageImageFormat
      if (gl::isFormatStorage(m_gl, format)) {
        result.bufferFeatures |= VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT;

        if (format == VK_FORMAT_R32_UINT || format == VK_FORMAT_R32_SINT)
          result.bufferFeatures |= VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_ATOMIC_BIT;
      }
    }

    return result;
  }


  VkResult DxvkAdapter::imageFormatProperties(
    VkFormat                  format,
    VkImageType               type,
    VkImageTiling             tiling,
    VkImageUsageFlags         usage,
    VkImageCreateFlags        flags,
    VkImageFormatProperties&  properties) const {
    VkFormatProperties formatProps = formatProperties(format);
    VkFormatFeatureFlags features = tiling == VK_IMAGE_TILING_OPTIMAL
      ? formatProps.optimalTilingFeatures
      : formatProps.linearTilingFeatures;

    if (!features)
      return VK_ERROR_FORMAT_NOT_SUPPORTED;

    // With extended usage, only the view formats need the usage
    if (flags & VK_IMAGE_CREATE_EXTENDED_USAGE_BIT)
      usage = 0;

    if ((usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) && !(features & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT))
      return VK_ERROR_FORMAT_NOT_SUPPORTED;

    if ((usage & VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) && !(features & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
      return VK_ERROR_FORMAT_NOT_SUPPORTED;

    if ((usage & VK_IMAGE_USAGE_STORAGE_BIT) && !(features & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT))
      return VK_ERROR_FORMAT_NOT_SUPPORTED;

    // Compressed textures need two dimensions, GL 4.6 section 8.7
    if (type == VK_IMAGE_TYPE_1D && gl::lookupFormat(m_gl, format).compressed)
      return VK_ERROR_FORMAT_NOT_SUPPORTED;

    uint32_t maxSize = type == VK_IMAGE_TYPE_3D
      ? uint32_t(m_gl.max3DTextureSize)
      : uint32_t(m_gl.maxTextureSize);

    properties.maxExtent = { maxSize, type == VK_IMAGE_TYPE_1D ? 1u : maxSize, type == VK_IMAGE_TYPE_3D ? maxSize : 1u };
    properties.maxMipLevels = 1;

    while ((1u << properties.maxMipLevels) <= maxSize)
      properties.maxMipLevels += 1;

    properties.maxArrayLayers = type == VK_IMAGE_TYPE_3D ? 1 : uint32_t(m_gl.maxArrayLayers);
    properties.sampleCounts = VK_SAMPLE_COUNT_1_BIT;

    if (tiling == VK_IMAGE_TILING_OPTIMAL && type == VK_IMAGE_TYPE_2D
     && !(flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT)
     && (features & (VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)))
      properties.sampleCounts = m_deviceInfo.core.properties.limits.framebufferColorSampleCounts;

    properties.maxResourceSize = VkDeviceSize(1) << 31;
    return VK_SUCCESS;
  }


  Rc<DxvkDevice> DxvkAdapter::createDevice(
    const Rc<DxvkInstance>&   instance,
          DxvkDeviceFeatures  enabledFeatures) {
    return new DxvkDevice(instance, this);
  }


  void DxvkAdapter::notifyHeapMemoryAlloc(uint32_t heap, VkDeviceSize bytes) {
    if (heap < m_heapAlloc.size())
      m_heapAlloc[heap] += bytes;
  }


  void DxvkAdapter::notifyHeapMemoryFree(uint32_t heap, VkDeviceSize bytes) {
    if (heap < m_heapAlloc.size())
      m_heapAlloc[heap] -= bytes;
  }


  bool DxvkAdapter::matchesDriver(
          DxvkGpuVendor       vendor,
          VkDriverIdKHR       driver,
          uint32_t            minVer,
          uint32_t            maxVer) const {
    // Driver workarounds are written for Vulkan drivers.
    return false;
  }


  bool DxvkAdapter::matchesDriver(VkDriverIdKHR driver) const {
    return false;
  }


  bool DxvkAdapter::hasDegradedFeatures(const DxvkDeviceFeatures& features) {
    return s_degraded.load();
  }


  static const char* d3dLevelName(uint32_t level) {
    switch (level) {
      case 0xb000: return "11_0";
      case 0xa100: return "10_1";
      case 0xa000: return "10_0";
      default:     return "none";
    }
  }


  void DxvkAdapter::logAdapterInfo() const {
    Logger::info(str::format(m_gl.renderer, ":",
      "\n  GL version     : ", m_gl.version,
      "\n  GL vendor      : ", m_gl.vendor,
      "\n  Backend mode   : ", gl::Functions::modeName(m_gl.mode),
      "\n  PCI IDs        : ", std::hex, m_gl.pciVendorId, ":", m_gl.pciDeviceId, std::dec,
      "\n  Video memory   : ", m_gl.videoMemoryMb, " MB",
      "\n  D3D11 level    : ", d3dLevelName(m_gl.d3dFeatureLevel())));

    const gl::Features& f = m_gl.features;

    Logger::info(str::format("GL features:",
      "\n  buffer storage        : ", f.bufferStorage,
      "\n  clip control          : ", f.clipControl,
      "\n  compute shaders       : ", f.computeShader,
      "\n  sync objects          : ", f.sync,
      "\n  timer queries         : ", f.timerQuery,
      "\n  base vertex           : ", f.baseVertex,
      "\n  instanced arrays      : ", f.instancedArrays,
      "\n  S3TC                  : ", f.textureCompressionS3tc,
      "\n  RGTC                  : ", f.textureCompressionRgtc,
      "\n  texture swizzle       : ", f.textureSwizzle,
      "\n  texture rg            : ", f.textureRg,
      "\n  signed normalized     : ", f.textureSnorm,
      "\n  signed render targets : ", f.renderSnorm,
      "\n  sRGB decode           : ", f.textureSrgbDecode,
      "\n  texture barrier       : ", f.textureBarrier,
      "\n  depth clamp           : ", f.depthClamp,
      "\n  anisotropic filtering : ", f.anisotropicFilter,
      "\n  copy image            : ", f.copyImage,
      "\n  program binaries      : ", f.programBinary,
      "\n  parallel compile      : ", f.parallelShaderCompile,
      "\n  dual source blending  : ", f.dualSourceBlend,
      "\n  geometry shaders      : ", f.geometryShader,
      "\n  transform feedback    : ", f.transformFeedback,
      "\n  tessellation          : ", f.tessellation,
      "\n  image load store      : ", f.imageLoadStore,
      "\n  storage buffers       : ", f.storageBuffer,
      "\n  draw indirect         : ", f.drawIndirect,
      "\n  viewport arrays       : ", f.viewportArray,
      "\n  texture views         : ", f.textureView,
      "\n  stencil texturing     : ", f.stencilTexturing,
      "\n  mirror clamp to edge  : ", f.mirrorClampToEdge,
      "\n  pipeline statistics   : ", f.pipelineStatistics));

    logDegradedFeatures();
  }


  void DxvkAdapter::logDegradedFeatures() const {
    const gl::Features& f = m_gl.features;
    bool legacy = m_gl.mode == gl::Mode::Legacy;

    std::vector<std::string> notes;

    if (legacy)
      notes.push_back("Legacy mode. Shaders using integer bit operations fail to compile.");

    if (legacy && !f.provokingVertex)
      notes.push_back("Provoking vertex unsupported. Flat shaded primitives take the color of their last vertex instead of the first.");

    if (!f.transformFeedback) {
      notes.push_back("Transform feedback unsupported. D3D9 ProcessVertices is unavailable: "
        "missing particles, grass or skinned geometry in the few games using it.");
    }

    if (!f.instancedArrays)
      notes.push_back("Instanced arrays unsupported. Instanced geometry is drawn once.");

    if (!f.textureCompressionS3tc)
      notes.push_back("S3TC unsupported. DXT compressed textures cannot be created.");

    if (!f.timerQuery)
      notes.push_back("Timer queries unsupported. HUD GPU load and timestamp queries are unavailable.");

    if (!f.computeShader)
      notes.push_back("Compute shaders unsupported. Video and bump map formats needing conversion "
        "(YUY2, UYVY, NV12, YV12, L6V5U5, X8L8V8U8, A2W10V10U10, W11V11U10) are unavailable.");

    if (!f.depthClamp)
      notes.push_back("Depth clamp unsupported. Geometry that should be clamped at the far plane is clipped.");

    if (!f.mirrorClampToEdge)
      notes.push_back("Mirror clamp to edge unsupported. D3DTADDRESS_MIRRORONCE repeats past the first mirror.");

    // D3D10 and up use views far more than D3D9, which needs none of these
    if (!f.textureView && m_gl.d3dFeatureLevel()) {
      notes.push_back("Texture views unsupported. Views of single array layers or cube faces, "
        "and views that reinterpret the format, sample the whole image in its own format.");
    }

    if (!f.stencilTexturing && m_gl.d3dFeatureLevel())
      notes.push_back("Stencil texturing unsupported. Shaders reading stencil get depth.");

    if (!f.textureSrgbDecode)
      notes.push_back("sRGB decode control unsupported. D3DSAMP_SRGBTEXTURE is ignored for linear textures.");

    if (notes.empty()) {
      Logger::info("Degraded features: none");
      return;
    }

    Logger::warn(str::format("Degraded features: ", notes.size(), " unsupported, rendering may be incorrect:"));

    for (const auto& note : notes)
      Logger::warn(str::format("  ", note));
  }

}

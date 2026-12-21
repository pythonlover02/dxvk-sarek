#pragma once

#include "../dxvk/dxvk_device_info.h"
#include "../dxvk/dxvk_extensions.h"
#include "../dxvk/dxvk_include.h"

#include "dxgl_include.h"

namespace dxvk {

  class DxvkDevice;
  class DxvkInstance;

  enum class DxvkGpuVendor : uint16_t {
    Amd    = 0x1002,
    Nvidia = 0x10de,
    Intel  = 0x8086,
  };

  struct DxvkAdapterMemoryHeapInfo {
    VkMemoryHeapFlags heapFlags;
    VkDeviceSize memoryBudget;
    VkDeviceSize memoryAllocated;
  };

  struct DxvkAdapterMemoryInfo {
    uint32_t                  heapCount;
    DxvkAdapterMemoryHeapInfo heaps[VK_MAX_MEMORY_HEAPS];
  };

  struct DxvkAdapterQueueIndices {
    uint32_t graphics;
    uint32_t transfer;
  };


  /**
   * \brief GL adapter
   */
  class DxvkAdapter : public RcObject {

  public:

    DxvkAdapter(const gl::Functions& gl);

    ~DxvkAdapter();

    Rc<vk::InstanceFn> vki() const {
      return nullptr;
    }

    VkPhysicalDevice handle() const {
      return VK_NULL_HANDLE;
    }

    const VkPhysicalDeviceProperties& deviceProperties() const {
      return m_deviceInfo.core.properties;
    }

    const DxvkDeviceInfo& devicePropertiesExt() const {
      return m_deviceInfo;
    }

    const DxvkDeviceFeatures& features() const {
      return m_deviceFeatures;
    }

    bool checkFeatureSupport(
      const DxvkDeviceFeatures& required) const;

    DxvkAdapterMemoryInfo getMemoryHeapInfo() const;

    VkPhysicalDeviceMemoryProperties memoryProperties() const;

    VkFormatProperties formatProperties(
      VkFormat format) const;

    VkResult imageFormatProperties(
      VkFormat                  format,
      VkImageType               type,
      VkImageTiling             tiling,
      VkImageUsageFlags         usage,
      VkImageCreateFlags        flags,
      VkImageFormatProperties&  properties) const;

    Rc<DxvkDevice> createDevice(
      const Rc<DxvkInstance>&   instance,
            DxvkDeviceFeatures  enabledFeatures);

    void notifyHeapMemoryAlloc(
            uint32_t            heap,
            VkDeviceSize        bytes);

    void notifyHeapMemoryFree(
            uint32_t            heap,
            VkDeviceSize        bytes);

    bool matchesDriver(
            DxvkGpuVendor       vendor,
            VkDriverIdKHR       driver,
            uint32_t            minVer,
            uint32_t            maxVer) const;

    bool matchesDriver(
            VkDriverIdKHR       driver) const;

    static bool hasDegradedFeatures(
      const DxvkDeviceFeatures& features);

    void logAdapterInfo() const;

    bool isUnifiedMemoryArchitecture() const {
      return false;
    }

    const gl::Functions& glInfo() const {
      return m_gl;
    }

    void logDegradedFeatures() const;

  private:

    gl::Functions       m_gl;

    DxvkDeviceInfo      m_deviceInfo     = { };
    DxvkDeviceFeatures  m_deviceFeatures = { };

    std::array<std::atomic<VkDeviceSize>, 2> m_heapAlloc = { };

    static std::atomic<bool> s_degraded;

    void initDeviceInfo();

    void initDeviceFeatures();

  };

}

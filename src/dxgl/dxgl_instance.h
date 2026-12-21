#pragma once

#include "../util/config/config.h"

#include "../dxvk/dxvk_options.h"

#include "dxgl_adapter.h"

namespace dxvk {

  /**
   * \brief GL instance
   */
  class DxvkInstance : public RcObject {

  public:

    DxvkInstance();

    ~DxvkInstance();

    Rc<vk::InstanceFn> vki() const {
      return nullptr;
    }

    VkInstance handle() {
      return VK_NULL_HANDLE;
    }

    size_t adapterCount() {
      return m_adapters.size();
    }

    Rc<DxvkAdapter> enumAdapters(
            uint32_t      index) const;

    Rc<DxvkAdapter> findAdapterByLuid(
      const void*         luid) const;

    Rc<DxvkAdapter> findAdapterByDeviceId(
            uint16_t      vendorId,
            uint16_t      deviceId) const;

    const Config& config() const {
      return m_config;
    }

    const DxvkOptions& options() const {
      return m_options;
    }

    const DxvkInstanceExtensions& extensions() const {
      return m_extensions;
    }

  private:

    Config                  m_config;
    DxvkOptions             m_options;
    DxvkInstanceExtensions  m_extensions;

    std::vector<Rc<DxvkAdapter>> m_adapters;

    void probeAdapter();

    void applyModeDefaults(const gl::Functions& gl);

  };

}

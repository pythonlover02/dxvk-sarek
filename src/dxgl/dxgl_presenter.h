#pragma once

#include <vector>

#include "../util/log/log.h"
#include "../util/util_error.h"
#include "../util/util_fps_limiter.h"
#include "../util/util_math.h"
#include "../util/util_string.h"

#include "../vulkan/vulkan_loader.h"

#include "dxgl_image.h"

namespace dxvk {
  class DxvkDevice;
  class GlState;
}

namespace dxvk::vk {

  struct PresenterDesc {
    VkExtent2D          imageExtent;
    uint32_t            imageCount;
    uint32_t            numFormats;
    VkSurfaceFormatKHR  formats[4];
    uint32_t            numPresentModes;
    VkPresentModeKHR    presentModes[4];
    VkFullScreenExclusiveEXT fullScreenExclusive;
    VkCompositeAlphaFlagBitsKHR compositeAlpha;
    VkBool32            clipped;
  };

  struct PresenterInfo {
    VkSurfaceFormatKHR  format;
    VkPresentModeKHR    presentMode;
    VkExtent2D          imageExtent;
    uint32_t            imageCount;
  };

  struct PresenterFeatures {
    bool                fullScreenExclusive : 1;
  };

  struct PresenterDevice {
    uint32_t            queueFamily = 0;
    VkQueue             queue       = VK_NULL_HANDLE;
    VkPhysicalDevice    adapter     = VK_NULL_HANDLE;
    PresenterFeatures   features    = { };
  };

  struct PresenterImage {
    VkImage     image = VK_NULL_HANDLE;
    VkImageView view  = VK_NULL_HANDLE;
  };

  struct PresenterSync {
    VkSemaphore acquire;
    VkSemaphore present;
  };


  /**
   * \brief GL presenter
   */
  class Presenter : public RcObject {

  public:

    Presenter(
            HWND            window,
      const Rc<InstanceFn>& vki,
      const Rc<DeviceFn>&   vkd,
            PresenterDevice device,
      const PresenterDesc&  desc);

    ~Presenter();

    PresenterInfo info() const;

    PresenterImage getImage(
            uint32_t        index) const;

    VkResult acquireNextImage(
            PresenterSync&  sync,
            uint32_t&       index);

    VkResult presentImage();

    VkResult recreateSwapChain(
      const PresenterDesc&  desc);

    void setFrameRateLimit(double frameRate, const FpsLimitOptions& options);

    bool hasSwapChain() const {
      return m_hasSwapChain;
    }

    VkResult presentGl(GlState& state);

  private:

    HWND                m_window = nullptr;
    PresenterInfo       m_info   = { };
    bool                m_hasSwapChain = false;

    std::vector<Rc<GlTexture>> m_images;

    uint32_t            m_imageIndex = 0;

    FpsLimiter          m_fpsLimiter;

    DxvkDevice*         m_device = nullptr;

    void createImages(const PresenterDesc& desc);

    VkExtent2D pickImageExtent(VkExtent2D desired) const;

    VkSurfaceFormatKHR pickFormat(const PresenterDesc& desc) const;

    VkPresentModeKHR pickPresentMode(const PresenterDesc& desc) const;

  };

}

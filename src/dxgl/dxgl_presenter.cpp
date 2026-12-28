#include "dxgl_device.h"
#include "dxgl_presenter.h"
#include "dxgl_state.h"

namespace dxvk::vk {

  Presenter::Presenter(
          HWND            window,
    const Rc<InstanceFn>& vki,
    const Rc<DeviceFn>&   vkd,
          PresenterDevice device,
    const PresenterDesc&  desc)
  : m_window(window),
    m_device(gl::fromHandle<DxvkDevice>(device.queue)) {
    createImages(desc);
  }


  Presenter::~Presenter() {

  }


  PresenterInfo Presenter::info() const {
    return m_info;
  }


  PresenterImage Presenter::getImage(uint32_t index) const {
    PresenterImage result;
    result.image = gl::toHandle<VkImage>(m_images.at(index).ptr());
    result.view  = VK_NULL_HANDLE;
    return result;
  }


  VkResult Presenter::acquireNextImage(PresenterSync& sync, uint32_t& index) {
    sync.acquire = VK_NULL_HANDLE;
    sync.present = VK_NULL_HANDLE;

    index = m_imageIndex;
    return VK_SUCCESS;
  }


  VkResult Presenter::presentImage() {
    return VK_SUCCESS;
  }


  VkResult Presenter::recreateSwapChain(const PresenterDesc& desc) {
    createImages(desc);
    return VK_SUCCESS;
  }


  void Presenter::setFrameRateLimit(double frameRate, const FpsLimitOptions& options) {
    m_fpsLimiter.setTargetFrameRate(frameRate, options);
  }


  VkResult Presenter::presentGl(GlState& state) {
    uint32_t index = m_imageIndex;

    if (!::IsWindow(m_window))
      return VK_ERROR_SURFACE_LOST_KHR;

    GlTexture* texture = m_images[index].ptr();

    // Can be empty, right after a reset for example.
    if (!texture->name())
      return VK_SUCCESS;

    // Adaptive vsync tears only when a frame is late, like fifo_relaxed
    int32_t interval = 0;

    if (m_info.presentMode == VK_PRESENT_MODE_FIFO_KHR)
      interval = 1;
    else if (m_info.presentMode == VK_PRESENT_MODE_FIFO_RELAXED_KHR)
      interval = m_device->gl().features.swapControlTear ? -1 : 1;

    m_fpsLimiter.delayBeforePresent();

    state.presentTexture(texture,
      m_info.imageExtent.width, m_info.imageExtent.height,
      m_window, interval);

    m_fpsLimiter.delayAfterPresent();

    return VK_SUCCESS;
  }


  void Presenter::createImages(const PresenterDesc& desc) {
    m_info.format       = pickFormat(desc);
    m_info.presentMode  = pickPresentMode(desc);
    m_info.imageExtent  = pickImageExtent(desc.imageExtent);
    // Everything runs in submission order on one thread,
    // so one image is enough.
    m_info.imageCount   = 1;

    m_images.clear();

    for (uint32_t i = 0; i < m_info.imageCount; i++)
      m_images.push_back(new GlTexture(m_device));

    m_imageIndex = 0;
    m_hasSwapChain = true;
  }


  VkExtent2D Presenter::pickImageExtent(VkExtent2D desired) const {
    if (desired.width && desired.height)
      return desired;

    RECT rect = { };
    ::GetClientRect(m_window, &rect);

    return VkExtent2D {
      uint32_t(std::max<LONG>(rect.right - rect.left, 1)),
      uint32_t(std::max<LONG>(rect.bottom - rect.top, 1)) };
  }


  VkSurfaceFormatKHR Presenter::pickFormat(const PresenterDesc& desc) const {
    // Offscreen textures, any renderable format works.
    for (uint32_t i = 0; i < desc.numFormats; i++) {
      switch (desc.formats[i].format) {
        case VK_FORMAT_B8G8R8A8_UNORM:
        case VK_FORMAT_R8G8B8A8_UNORM:
        case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
        case VK_FORMAT_B5G6R5_UNORM_PACK16:
          return desc.formats[i];
        default:
          break;
      }
    }

    return VkSurfaceFormatKHR { VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
  }


  VkPresentModeKHR Presenter::pickPresentMode(const PresenterDesc& desc) const {
    return desc.numPresentModes ? desc.presentModes[0] : VK_PRESENT_MODE_FIFO_KHR;
  }

}

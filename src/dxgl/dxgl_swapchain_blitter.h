#pragma once

#include "dxgl_device.h"
#include "dxgl_context.h"

namespace dxvk {

  struct DxvkGammaCp {
    uint16_t r, g, b, a;
  };

  /**
   * \brief Swap chain blitter
   */
  class DxvkSwapchainBlitter : public RcObject {

  public:

    DxvkSwapchainBlitter(const Rc<DxvkDevice>& device);

    ~DxvkSwapchainBlitter();

    void presentImage(
            DxvkContext*        ctx,
      const Rc<DxvkImageView>&  dstView,
            VkRect2D            dstRect,
      const Rc<DxvkImageView>&  srcView,
            VkRect2D            srcRect);

    void setGammaRamp(
            uint32_t            cpCount,
      const DxvkGammaCp*        cpData);

  private:

    Rc<DxvkDevice>        m_device;

    dxvk::mutex           m_mutex;
    std::vector<uint16_t> m_gammaRamp;
    uint64_t              m_gammaRevision = 0;

  };

}

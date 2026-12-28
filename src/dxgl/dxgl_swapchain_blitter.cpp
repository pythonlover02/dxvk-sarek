#include "dxgl_state.h"
#include "dxgl_swapchain_blitter.h"

namespace dxvk {

  DxvkSwapchainBlitter::DxvkSwapchainBlitter(const Rc<DxvkDevice>& device)
  : m_device(device) {

  }


  DxvkSwapchainBlitter::~DxvkSwapchainBlitter() {

  }


  void DxvkSwapchainBlitter::presentImage(
          DxvkContext*        ctx,
    const Rc<DxvkImageView>&  dstView,
          VkRect2D            dstRect,
    const Rc<DxvkImageView>&  srcView,
          VkRect2D            srcRect) {
    std::shared_ptr<std::vector<uint16_t>> gamma;
    uint64_t revision;

    { std::lock_guard<dxvk::mutex> lock(m_mutex);
      if (!m_gammaRamp.empty())
        gamma = std::make_shared<std::vector<uint16_t>>(m_gammaRamp);
      revision = m_gammaRevision;
    }

    ctx->trackGlResource(dstView->image(), DxvkAccess::Write);
    ctx->trackGlResource(srcView->image(), DxvkAccess::Read);
    ctx->trackGlObject(dstView);
    ctx->trackGlObject(srcView);

    // The HUD draws into whatever the blitter leaves bound
    DxvkRenderTargets targets;
    targets.color[0].view = dstView;
    targets.color[0].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ctx->bindRenderTargets(targets);

    // Black borders, same as the Vulkan blitter.
    VkClearValue black = { };

    ctx->emitGlCommand([
      cDst = dstView.ptr(), dstRect,
      cSrc = srcView.ptr(), srcRect,
      gamma, revision, black
    ] (GlState& state) mutable {
      VkExtent3D dstExtent = cDst->mipLevelExtent(0);

      // Empty rects mean the whole image, d3d11 always passes those
      if (!dstRect.extent.width || !dstRect.extent.height)
        dstRect = { { 0, 0 }, { dstExtent.width, dstExtent.height } };

      if (!srcRect.extent.width || !srcRect.extent.height) {
        VkExtent3D srcExtent = cSrc->mipLevelExtent(0);
        srcRect = { { 0, 0 }, { srcExtent.width, srcExtent.height } };
      }

      bool fullRect = !dstRect.offset.x && !dstRect.offset.y
        && dstRect.extent.width == dstExtent.width
        && dstRect.extent.height == dstExtent.height;

      // Usual case, let present read the back buffer directly
      if (fullRect && !gamma && cSrc->image()->info().sampleCount == VK_SAMPLE_COUNT_1_BIT) {
        state.presentBlit(cDst, cSrc, srcRect);
        return;
      }

      if (!fullRect)
        state.clearView(cDst, VK_IMAGE_ASPECT_COLOR_BIT, black, nullptr);

      state.blitGamma(cDst, dstRect, cSrc, srcRect,
        gamma ? gamma->data() : nullptr,
        gamma ? uint32_t(gamma->size() / 4) : 0u,
        revision);
    });
  }


  void DxvkSwapchainBlitter::setGammaRamp(
          uint32_t            cpCount,
    const DxvkGammaCp*        cpData) {
    std::lock_guard<dxvk::mutex> lock(m_mutex);

    m_gammaRamp.clear();

    if (cpCount) {
      m_gammaRamp.resize(4 * cpCount);

      for (uint32_t i = 0; i < cpCount; i++) {
        m_gammaRamp[4 * i + 0] = cpData[i].r;
        m_gammaRamp[4 * i + 1] = cpData[i].g;
        m_gammaRamp[4 * i + 2] = cpData[i].b;
        m_gammaRamp[4 * i + 3] = cpData[i].a;
      }
    }

    m_gammaRevision += 1;
  }

}

#pragma once

#include "dxgl_device.h"

#include "../dxvk/hud/dxvk_hud_font.h"

namespace dxvk::hud {

  struct HudPos {
    float x;
    float y;
  };

  struct HudColor {
    float r;
    float g;
    float b;
    float a;
  };

  struct HudNormColor {
    uint8_t a;
    uint8_t b;
    uint8_t g;
    uint8_t r;
  };

  struct HudGraphPoint {
    float         value;
    HudNormColor  color;
  };


  /**
   * \brief HUD renderer
   */
  class HudRenderer {

  public:

    HudRenderer(
      const Rc<DxvkDevice>&   device);

    ~HudRenderer();

    void beginFrame(
      const Rc<DxvkContext>&  context,
            VkExtent2D        surfaceSize,
            float             scale,
            float             opacity);

    void drawText(
            float             size,
            HudPos            pos,
            HudColor          color,
      const std::string&      text);

    void drawGraph(
            HudPos            pos,
            HudPos            size,
            size_t            pointCount,
      const HudGraphPoint*    pointData);

    VkExtent2D surfaceSize() const {
      return m_surfaceSize;
    }

    float scale() const {
      return m_scale;
    }

    struct Vertex {
      float   x, y;
      float   u, v;
      uint8_t r, g, b, a;
    };

  private:

    float               m_scale   = 1.0f;
    float               m_opacity = 1.0f;
    VkExtent2D          m_surfaceSize = { };

    Rc<DxvkDevice>      m_device;
    Rc<DxvkContext>     m_context;

    Rc<DxvkImage>       m_fontImage;
    Rc<DxvkImageView>   m_fontView;
    bool                m_fontUploaded = false;

    void submitVertices(std::vector<Vertex>&& vertices, bool textured);

  };

}

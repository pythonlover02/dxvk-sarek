#include <cmath>

#include "dxgl_hud_renderer.h"
#include "dxgl_state.h"

namespace dxvk::hud {

  namespace {

    uint8_t linearToSrgb(float value) {
      value = std::clamp(value, 0.0f, 1.0f);
      value = value <= 0.0031308f
        ? value * 12.92f
        : 1.055f * float(std::pow(double(value), 1.0 / 2.4)) - 0.055f;
      return uint8_t(value * 255.0f + 0.5f);
    }

    uint8_t toUnorm(float value) {
      return uint8_t(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
    }

  }


  HudRenderer::HudRenderer(const Rc<DxvkDevice>& device)
  : m_device(device) {

  }


  HudRenderer::~HudRenderer() {

  }


  void HudRenderer::beginFrame(
    const Rc<DxvkContext>&  context,
          VkExtent2D        surfaceSize,
          float             scale,
          float             opacity) {
    m_context     = context;
    m_surfaceSize = surfaceSize;
    m_scale       = scale;
    m_opacity     = opacity;

    if (!m_fontImage.ptr()) {
      DxvkImageCreateInfo info = { };
      info.type        = VK_IMAGE_TYPE_2D;
      info.format      = VK_FORMAT_R8_UNORM;
      info.sampleCount = VK_SAMPLE_COUNT_1_BIT;
      info.extent      = { g_hudFont.width, g_hudFont.height, 1 };
      info.numLayers   = 1;
      info.mipLevels   = 1;
      info.usage       = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
      info.tiling      = VK_IMAGE_TILING_OPTIMAL;
      info.layout      = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

      m_fontImage = m_device->createImage(info, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

      DxvkImageViewCreateInfo viewInfo;
      viewInfo.type      = VK_IMAGE_VIEW_TYPE_2D;
      viewInfo.format    = VK_FORMAT_R8_UNORM;
      viewInfo.usage     = VK_IMAGE_USAGE_SAMPLED_BIT;
      viewInfo.aspect    = VK_IMAGE_ASPECT_COLOR_BIT;
      viewInfo.minLevel  = 0;
      viewInfo.numLevels = 1;
      viewInfo.minLayer  = 0;
      viewInfo.numLayers = 1;

      m_fontView = m_device->createImageView(m_fontImage, viewInfo);
    }

    if (!m_fontUploaded) {
      VkImageSubresourceLayers subresources = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };

      context->uploadImage(m_fontImage, subresources, g_hudFont.texture,
        g_hudFont.width, g_hudFont.width * g_hudFont.height);

      m_fontUploaded = true;
    }
  }


  void HudRenderer::drawText(
          float             size,
          HudPos            pos,
          HudColor          color,
    const std::string&      text) {
    if (text.empty())
      return;

    if (m_opacity != 1.0f)
      color.a *= m_opacity;

    // Same glyph math as the Vulkan text shader.
    std::vector<Vertex> vertices;
    vertices.reserve(text.size() * 6);

    float sizeFactor = size / float(g_hudFont.size);
    float invW = 1.0f / float(g_hudFont.width);
    float invH = 1.0f / float(g_hudFont.height);

    uint8_t r = linearToSrgb(color.r);
    uint8_t g = linearToSrgb(color.g);
    uint8_t b = linearToSrgb(color.b);
    uint8_t a = toUnorm(color.a);

    for (size_t i = 0; i < text.size(); i++) {
      const HudGlyph* glyph = nullptr;
      uint32_t codePoint = uint8_t(text[i]);

      for (uint32_t j = 0; j < g_hudFont.charCount; j++) {
        if (g_hudFont.glyphs[j].codePoint == codePoint) {
          glyph = &g_hudFont.glyphs[j];
          break;
        }
      }

      if (!glyph)
        continue;

      float advance = float(g_hudFont.advance) * float(i);

      auto vertex = [&] (float cx, float cy) {
        float lx = float(glyph->w) * cx - float(glyph->originX) + advance;
        float ly = float(glyph->h) * cy - float(glyph->originY);

        Vertex v;
        v.x = (pos.x + sizeFactor * lx) * m_scale;
        v.y = (pos.y + sizeFactor * ly) * m_scale;
        v.u = (float(glyph->x) + cx * float(glyph->w)) * invW;
        v.v = (float(glyph->y) + cy * float(glyph->h)) * invH;
        v.r = r; v.g = g; v.b = b; v.a = a;
        return v;
      };

      Vertex v00 = vertex(0.0f, 0.0f);
      Vertex v10 = vertex(1.0f, 0.0f);
      Vertex v01 = vertex(0.0f, 1.0f);
      Vertex v11 = vertex(1.0f, 1.0f);

      vertices.push_back(v00);
      vertices.push_back(v10);
      vertices.push_back(v01);
      vertices.push_back(v01);
      vertices.push_back(v10);
      vertices.push_back(v11);
    }

    submitVertices(std::move(vertices), true);
  }


  void HudRenderer::drawGraph(
          HudPos            pos,
          HudPos            size,
          size_t            pointCount,
    const HudGraphPoint*    pointData) {
    if (!pointCount)
      return;

    // One bar per point, looks the same as the Vulkan graph.
    std::vector<Vertex> vertices;
    vertices.reserve(pointCount * 6);

    float barWidth = size.x / float(pointCount);

    for (size_t i = 0; i < pointCount; i++) {
      const HudGraphPoint& p = pointData[i];

      float value = std::clamp(p.value, 0.0f, 1.0f);
      float x0 = (pos.x + barWidth * float(i)) * m_scale;
      float x1 = (pos.x + barWidth * float(i + 1)) * m_scale;
      float y1 = (pos.y + size.y) * m_scale;
      float y0 = (pos.y + size.y * (1.0f - value)) * m_scale;

      uint8_t r = linearToSrgb(float(p.color.r) / 255.0f);
      uint8_t g = linearToSrgb(float(p.color.g) / 255.0f);
      uint8_t b = linearToSrgb(float(p.color.b) / 255.0f);
      uint8_t a = toUnorm(float(p.color.a) / 255.0f * m_opacity);

      auto vertex = [&] (float x, float y) {
        Vertex v = { };
        v.x = x; v.y = y;
        v.r = r; v.g = g; v.b = b; v.a = a;
        return v;
      };

      vertices.push_back(vertex(x0, y0));
      vertices.push_back(vertex(x1, y0));
      vertices.push_back(vertex(x0, y1));
      vertices.push_back(vertex(x0, y1));
      vertices.push_back(vertex(x1, y0));
      vertices.push_back(vertex(x1, y1));
    }

    submitVertices(std::move(vertices), false);
  }


  void HudRenderer::submitVertices(std::vector<Vertex>&& vertices, bool textured) {
    if (vertices.empty() || m_context == nullptr)
      return;

    auto data = std::make_shared<std::vector<Vertex>>(std::move(vertices));

    m_context->trackGlResource(m_fontImage, DxvkAccess::Read);
    m_context->trackGlObject(m_fontView);

    m_context->emitGlCommand([
      data, textured,
      cFont = m_fontView.ptr(),
      cSize = m_surfaceSize
    ] (GlState& state) {
      state.drawHud(data->data(), data->size(), cFont, cSize, textured);
    });
  }

}

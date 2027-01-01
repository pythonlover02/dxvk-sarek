#include "d3d9_format_helpers.h"

#ifdef DXVK_BACKEND_GL
#include "../dxgl/dxgl_glsl_writer.h"
#include "../dxvk/dxvk_spec_const.h"
#else
#include <d3d9_convert_yuy2_uyvy.h>
#include <d3d9_convert_l6v5u5.h>
#include <d3d9_convert_x8l8v8u8.h>
#include <d3d9_convert_a2w10v10u10.h>
#include <d3d9_convert_w11v11u10.h>
#include <d3d9_convert_nv12.h>
#include <d3d9_convert_yv12.h>
#endif

namespace dxvk {

#ifdef DXVK_BACKEND_GL
  namespace {

    /// The functions of d3d9_convert_common.h
    const char* g_convertCommon = R"(
float unormalize(uint value, int bits) {
  int range = (1 << bits) - 1;
  return float(value) / float(range);
}

float snormalize(int value, int bits) {
  int range = (1 << (bits - 1)) - 1;
  return max(float(value) / float(range), -1.0);
}

float unpackUnorm(uint p) {
  return float(p) / 255.0;
}

vec2 unpackUnorm2x8(uint p) {
  uvec2 value = uvec2(p & 0xFFu, p >> 8);
  return vec2(unpackUnorm(value.x), unpackUnorm(value.y));
}

const mat3x4 g_yuv_to_rgb = mat3x4(
  vec4(298 / 256,  0,          409 / 256, 0.5),
  vec4(298 / 256, -100 / 256, -208 / 256, 0.5),
  vec4(298 / 256,  516 / 256,  0,         0.5));

vec4 convertYUV(vec3 yuv) {
  vec3 value = vec4(yuv, 1.0 / 255.0) * g_yuv_to_rgb;
  return vec4(clamp(value, 0.0, 1.0), 1.0);
}

const mat3 g_bt709_to_rgb = mat3(
  vec3(1.164,  0.0,    1.793),
  vec3(1.164, -0.213, -0.533),
  vec3(1.164,  2.112,  0.0));

vec4 convertBT_709(vec3 cde) {
  return vec4(clamp(cde * g_bt709_to_rgb, 0.0, 1.0), 1.0);
}
)";


    /// Body of the conversion, inside the bounds check. The GLSL of
    /// the shaders in the shaders folder, which the Vulkan backend uses.
    const char* convertBody(D3D9ConversionFormat type) {
      switch (type) {
        case D3D9ConversionFormat_YUY2:
        case D3D9ConversionFormat_UYVY:
          return R"(
    vec4 data = unpackUnorm4x8(src_fetch(offset));

    // Flip around stuff for UYVY
    if (is_uyvy)
      data = data.yxwz;

    float y0 = data.x - (16.0  / 255.0);
    float u  = data.y - (128.0 / 255.0);
    float y1 = data.z - (16.0  / 255.0);
    float v  = data.w - (128.0 / 255.0);

    vec4 color0 = convertYUV(vec3(y0, u, v));
    vec4 color1 = convertYUV(vec3(y1, u, v));

    // YUY2 has a macropixel of [2, 1],
    // so each run writes 2 pixels.
    ivec2 writePos = thread_id.xy * ivec2(2, 1);

    imageStore(dst, ivec2(writePos.x,     writePos.y), color0);
    imageStore(dst, ivec2(writePos.x + 1, writePos.y), color1);
)";

        case D3D9ConversionFormat_L6V5U5:
          return R"(
    uint value = src_fetch(offset);

    // Sign-extend magic!
    int u5  = bitfieldExtract(int (value), 0,  5);
    int v5  = bitfieldExtract(int (value), 5,  5);
    uint l6 = bitfieldExtract(uint(value), 10, 6);

    vec4 color = vec4(
      snormalize(u5, 5),
      snormalize(v5, 5),
      unormalize(l6, 6),
      1.0);

    imageStore(dst, thread_id.xy, color);
)";

        case D3D9ConversionFormat_X8L8V8U8:
          return R"(
    uint value = src_fetch(offset);

    // Sign-extend magic!
    int  u8 = bitfieldExtract(int (value), 0,  8);
    int  v8 = bitfieldExtract(int (value), 8,  8);
    uint l8 = bitfieldExtract(uint(value), 16, 8);

    vec4 color = vec4(
      snormalize(u8, 8),
      snormalize(v8, 8),
      unormalize(l8, 8),
      1.0);

    imageStore(dst, thread_id.xy, color);
)";

        case D3D9ConversionFormat_A2W10V10U10:
          return R"(
    uint value = src_fetch(offset);

    // Sign-extend magic!
    int  u10 = bitfieldExtract(int (value), 0,  10);
    int  v10 = bitfieldExtract(int (value), 10, 10);
    int  w10 = bitfieldExtract(int (value), 20, 10);
    uint a2  = bitfieldExtract(uint(value), 30, 2);

    vec4 color = vec4(
      snormalize(u10, 10),
      snormalize(v10, 10),
      snormalize(w10, 10),
      unormalize(a2,  2));

    imageStore(dst, thread_id.xy, color);
)";

        case D3D9ConversionFormat_W11V11U10:
          return R"(
    uint value = src_fetch(offset);

    // Sign-extend magic!
    int  u10 = bitfieldExtract(int (value), 0,  10);
    int  v11 = bitfieldExtract(int (value), 10, 11);
    int  w11 = bitfieldExtract(int (value), 21, 11);

    vec4 color = vec4(
      snormalize(u10, 10),
      snormalize(v11, 10),
      snormalize(w11, 10),
      1.0);

    imageStore(dst, thread_id.xy, color);
)";

        case D3D9ConversionFormat_NV12:
          return R"(
    uvec2 pitch = extent;

    // Fetch 2 luminance samples.
    vec2 y = unpackUnorm2x8(src_fetch(offset)) - (16.0 / 255.0);

    // Go into the second plane to get the chroma data.
    // UV data is subsampled as [2, 2], so thread_id.y is
    // halved. The uint16 reads already account for thread_id.x
    offset = uint(thread_id.x)
           + uint(thread_id.y / 2) * pitch.x
           + pitch.x * pitch.y;

    vec2 uv = unpackUnorm2x8(src_fetch(offset)) - (128.0 / 255.0);

    // The NV12 format seems to use the BT.709 color space.
    vec4 color0 = convertBT_709(vec3(y.x, uv.x, uv.y));
    vec4 color1 = convertBT_709(vec3(y.y, uv.x, uv.y));

    // Written as a macropixel of [2, 1],
    // so each run writes 2 pixels.
    ivec2 writePos = thread_id.xy * ivec2(2, 1);

    imageStore(dst, ivec2(writePos.x,     writePos.y), color0);
    imageStore(dst, ivec2(writePos.x + 1, writePos.y), color1);
)";

        case D3D9ConversionFormat_YV12:
          return R"(
    uvec2 pitch = extent;

    // Fetch a Y, luminance sample.
    float y = unpackUnorm(src_fetch(offset)) - (16.0 / 255.0);

    // Go into the second plane to get a V, chroma sample
    offset = uint(thread_id.x / 2)
           + uint(thread_id.y / 2) * (pitch.x / 2u)
           + pitch.x * pitch.y;

    float v = unpackUnorm(src_fetch(offset)) - (128.0 / 255.0);

    // Go into the third plane to get a U, chroma sample
    offset += (pitch.x / 2u) * (pitch.y / 2u);
    float u = unpackUnorm(src_fetch(offset)) - (128.0 / 255.0);

    vec4 color = convertBT_709(vec3(y, u, v));

    imageStore(dst, thread_id.xy, color);
)";

        default:
          return nullptr;
      }
    }


    /// GLSL of a format conversion shader
    class D3D9FormatHelperGlslSource : public DxvkGlslSource {

    public:

      D3D9FormatHelperGlslSource(
              D3D9ConversionFormat type,
              uint32_t                    imageSlot,
              uint32_t                    bufferSlot)
      : m_type(type), m_imageSlot(imageSlot), m_bufferSlot(bufferSlot) { }

      bool translate(const gl::GlslOptions& options, gl::GlslShader& result) const override {
        gl::GlslWriter writer(GL_COMPUTE_SHADER, options, result);

        if (writer.legacy()) {
          result.error = "Format conversion needs compute shaders";
          return false;
        }

        writer.require("GL_ARB_compute_shader");
        writer.require("GL_ARB_shader_image_load_store");

        std::string dst = writer.imageResource(m_imageSlot, "writeonly ", "image2D",
          gl::GlslResourceKind::StorageImage, GL_TEXTURE_2D, false, false);
        std::string src = writer.imageResource(m_bufferSlot, "", "usamplerBuffer",
          gl::GlslResourceKind::TexelBuffer, 0, true, true);
        std::string range = src + "_range";

        // Reads past the view return zero, like robust buffer access
        std::string fetch = writer.convertTexel("(offset < uint(" + range + ".y) ? texelFetch("
          + src + ", int(offset) + " + range + ".x) : uvec4(0))", range + ".z", true);

        std::stringstream& decls = writer.decls();
        decls << "layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;\n";
        decls << g_convertCommon;
        decls << "uint src_fetch(uint offset) {\n  return " << fetch << ".r;\n}\n";

        if (m_type == D3D9ConversionFormat_YUY2 || m_type == D3D9ConversionFormat_UYVY)
          decls << "const bool is_uyvy = " << (writer.specValue(getSpecId(0)) ? "true" : "false") << ";\n";

        writer.line("ivec3 thread_id = ivec3(gl_GlobalInvocationID);");
        writer.line("uvec2 extent = uvec2(" + writer.pushInt(0, 2) + ");");
        writer.line("");
        writer.line("if (all(lessThan(uvec2(thread_id.xy), extent))) {");
        writer.line("  uint offset = uint(thread_id.x) + uint(thread_id.y) * extent.x;");

        // The writer names the storage image after its slot
        std::stringstream body(convertBody(m_type));
        std::string l;

        while (std::getline(body, l)) {
          for (size_t pos = l.find("imageStore(dst,"); pos != std::string::npos; pos = l.find("imageStore(dst,"))
            l.replace(pos, 15, "imageStore(" + dst + ",");

          if (!l.empty())
            writer.line(l.substr(2));
        }

        writer.line("}");
        writer.finish();
        return true;
      }

      gl::GlslStageInfo stageInfo() const override {
        return gl::GlslStageInfo();
      }

    private:

      D3D9ConversionFormat m_type;
      uint32_t                    m_imageSlot;
      uint32_t                    m_bufferSlot;

    };

  }
#endif

  D3D9FormatHelper::D3D9FormatHelper(const Rc<DxvkDevice>& device)
    : m_device(device), m_context(m_device->createContext()) {
    m_context->beginRecording(
      m_device->createCommandList());

    InitShaders();
  }


  void D3D9FormatHelper::Flush() {
    if (m_transferCommands != 0)
      FlushInternal();
  }


  void D3D9FormatHelper::ConvertFormat(
          D3D9_CONVERSION_FORMAT_INFO   conversionFormat,
    const Rc<DxvkImage>&                dstImage,
          VkImageSubresourceLayers      dstSubresource,
    const DxvkBufferSlice&              srcSlice) {
    switch (conversionFormat.FormatType) {
      case D3D9ConversionFormat_YUY2:
      case D3D9ConversionFormat_UYVY: {
        uint32_t specConstant = conversionFormat.FormatType == D3D9ConversionFormat_UYVY ? 1 : 0;
        ConvertGenericFormat(conversionFormat, dstImage, dstSubresource, srcSlice, VK_FORMAT_R32_UINT, specConstant, { 2u, 1u });
        break;
      }

      case D3D9ConversionFormat_NV12:
        ConvertGenericFormat(conversionFormat, dstImage, dstSubresource, srcSlice, VK_FORMAT_R16_UINT, 0, { 2u, 1u });
        break;

      case D3D9ConversionFormat_YV12:
        ConvertGenericFormat(conversionFormat, dstImage, dstSubresource, srcSlice, VK_FORMAT_R8_UINT, 0, { 1u, 1u });
        break;

      case D3D9ConversionFormat_L6V5U5:
        ConvertGenericFormat(conversionFormat, dstImage, dstSubresource, srcSlice, VK_FORMAT_R16_UINT, 0, { 1u, 1u });
        break;

      case D3D9ConversionFormat_X8L8V8U8:
        ConvertGenericFormat(conversionFormat, dstImage, dstSubresource, srcSlice, VK_FORMAT_R32_UINT, 0, { 1u, 1u });
        break;

      case D3D9ConversionFormat_A2W10V10U10:
        ConvertGenericFormat(conversionFormat, dstImage, dstSubresource, srcSlice, VK_FORMAT_R32_UINT, 0, { 1u, 1u });
        break;

      case D3D9ConversionFormat_W11V11U10:
        ConvertGenericFormat(conversionFormat, dstImage, dstSubresource, srcSlice, VK_FORMAT_R32_UINT, 0, { 1u, 1u });
        break;

      default:
        Logger::warn("Unimplemented format conversion");
    }
  }


  void D3D9FormatHelper::ConvertGenericFormat(
          D3D9_CONVERSION_FORMAT_INFO   videoFormat,
    const Rc<DxvkImage>&                dstImage,
          VkImageSubresourceLayers      dstSubresource,
    const DxvkBufferSlice&              srcSlice,
          VkFormat                      bufferFormat,
          uint32_t                      specConstantValue,
          VkExtent2D                    macroPixelRun) {
    DxvkImageViewCreateInfo imageViewInfo;
    imageViewInfo.type      = VK_IMAGE_VIEW_TYPE_2D;
    imageViewInfo.format    = dstImage->info().format;
    imageViewInfo.usage     = VK_IMAGE_USAGE_STORAGE_BIT;
    imageViewInfo.aspect    = dstSubresource.aspectMask;
    imageViewInfo.minLevel  = dstSubresource.mipLevel;
    imageViewInfo.numLevels = 1;
    imageViewInfo.minLayer  = dstSubresource.baseArrayLayer;
    imageViewInfo.numLayers = dstSubresource.layerCount;
    auto tmpImageView = m_device->createImageView(dstImage, imageViewInfo);

    VkExtent3D imageExtent = dstImage->mipLevelExtent(dstSubresource.mipLevel);
    imageExtent = VkExtent3D{ imageExtent.width  / macroPixelRun.width,
                              imageExtent.height / macroPixelRun.height,
                              1 };

    DxvkBufferViewCreateInfo bufferViewInfo;
    bufferViewInfo.format      = bufferFormat;
    bufferViewInfo.rangeOffset = srcSlice.offset();
    bufferViewInfo.rangeLength = srcSlice.length();
    auto tmpBufferView = m_device->createBufferView(srcSlice.buffer(), bufferViewInfo);

    m_context->setSpecConstant(VK_PIPELINE_BIND_POINT_COMPUTE, 0, specConstantValue);
    m_context->bindResourceView(BindingIds::Image,  tmpImageView, nullptr);
    m_context->bindResourceView(BindingIds::Buffer, nullptr,     tmpBufferView);
    m_context->bindShader(VK_SHADER_STAGE_COMPUTE_BIT, m_shaders[videoFormat.FormatType]);
    m_context->pushConstants(0, sizeof(VkExtent2D), &imageExtent);
    m_context->dispatch(
      (imageExtent.width  / 8) + (imageExtent.width  % 8),
      (imageExtent.height / 8) + (imageExtent.height % 8),
      1);

    // Reset the spec constants used...
    if (specConstantValue)
      m_context->setSpecConstant(VK_PIPELINE_BIND_POINT_COMPUTE, 0, 0);

    m_transferCommands += 1;
  }


#ifdef DXVK_BACKEND_GL
  void D3D9FormatHelper::InitShaders() {
    m_shaders[D3D9ConversionFormat_YUY2] = InitShader(D3D9ConversionFormat_YUY2);
    m_shaders[D3D9ConversionFormat_UYVY] = m_shaders[D3D9ConversionFormat_YUY2];
    m_shaders[D3D9ConversionFormat_L6V5U5] = InitShader(D3D9ConversionFormat_L6V5U5);
    m_shaders[D3D9ConversionFormat_X8L8V8U8] = InitShader(D3D9ConversionFormat_X8L8V8U8);
    m_shaders[D3D9ConversionFormat_A2W10V10U10] = InitShader(D3D9ConversionFormat_A2W10V10U10);
    m_shaders[D3D9ConversionFormat_W11V11U10] = InitShader(D3D9ConversionFormat_W11V11U10);
    m_shaders[D3D9ConversionFormat_NV12] = InitShader(D3D9ConversionFormat_NV12);
    m_shaders[D3D9ConversionFormat_YV12] = InitShader(D3D9ConversionFormat_YV12);
  }


  Rc<DxvkShader> D3D9FormatHelper::InitShader(D3D9ConversionFormat type) {
    Rc<DxvkShader> shader = new DxvkShader(GetShaderInfo(), SpirvCodeBuffer());
    shader->setGlslSource(new D3D9FormatHelperGlslSource(type, BindingIds::Image, BindingIds::Buffer));
    return shader;
  }
#else
  void D3D9FormatHelper::InitShaders() {
    m_shaders[D3D9ConversionFormat_YUY2] = InitShader(d3d9_convert_yuy2_uyvy);
    m_shaders[D3D9ConversionFormat_UYVY] = m_shaders[D3D9ConversionFormat_YUY2];
    m_shaders[D3D9ConversionFormat_L6V5U5] = InitShader(d3d9_convert_l6v5u5);
    m_shaders[D3D9ConversionFormat_X8L8V8U8] = InitShader(d3d9_convert_x8l8v8u8);
    m_shaders[D3D9ConversionFormat_A2W10V10U10] = InitShader(d3d9_convert_a2w10v10u10);
    m_shaders[D3D9ConversionFormat_W11V11U10] = InitShader(d3d9_convert_w11v11u10);
    m_shaders[D3D9ConversionFormat_NV12] = InitShader(d3d9_convert_nv12);
    m_shaders[D3D9ConversionFormat_YV12] = InitShader(d3d9_convert_yv12);
  }


  Rc<DxvkShader> D3D9FormatHelper::InitShader(SpirvCodeBuffer code) {
    return new DxvkShader(GetShaderInfo(), std::move(code));
  }
#endif


  DxvkShaderCreateInfo D3D9FormatHelper::GetShaderInfo() {
    static const std::array<DxvkResourceSlot, 2> resourceSlots = { {
      { BindingIds::Image,  VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,        VK_IMAGE_VIEW_TYPE_2D },
      { BindingIds::Buffer, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, VK_IMAGE_VIEW_TYPE_1D },
    } };

    DxvkShaderCreateInfo info;
    info.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    info.resourceSlotCount = resourceSlots.size();
    info.resourceSlots = resourceSlots.data();
    info.pushConstOffset = 0;
    info.pushConstSize = sizeof(VkExtent2D);
    return info;
  }


  void D3D9FormatHelper::FlushInternal() {
    m_context->flushCommandList();

    m_transferCommands = 0;
  }

}

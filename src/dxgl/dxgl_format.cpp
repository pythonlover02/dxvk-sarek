#include "dxgl_format.h"

namespace dxvk::gl {

  FormatInfo lookupFormat(const Functions& gl, VkFormat format) {
    const Features& f = gl.features;
    bool main = gl.mode == Mode::Main;

    FormatInfo r;

    auto color = [&r] (GLenum internal, GLenum fmt, GLenum type) {
      r.internalFormat = internal;
      r.format = fmt;
      r.type = type;
    };

    auto compressed = [&r] (GLenum internal) {
      r.internalFormat = internal;
      r.compressed = true;
    };

    // Without texture_rg, one channel formats live in luminance and
    // two channel formats in luminance and alpha
    auto luminance = [&r, &color] (GLenum internal, GLenum fmt, GLenum type) {
      color(internal, fmt, type);
      r.channels[1] = fmt == GL_LUMINANCE_ALPHA ? GL_ALPHA : GL_ZERO;
      r.channels[2] = GL_ZERO;
      r.channels[3] = GL_ONE;
    };

    auto depth = [&r] (GLenum internal, GLenum fmt, GLenum type) {
      r.internalFormat = internal;
      r.format = fmt;
      r.type = type;
      r.depthStencil = true;
    };

    switch (format) {
      case VK_FORMAT_R8G8B8A8_UNORM:
        color(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
        break;

      case VK_FORMAT_R8G8B8A8_SRGB:
        color(GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE);
        r.linearFormat = GL_RGBA8;
        break;

      case VK_FORMAT_B8G8R8A8_UNORM:
        color(GL_RGBA8, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV);
        break;

      case VK_FORMAT_B8G8R8A8_SRGB:
        color(GL_SRGB8_ALPHA8, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV);
        r.linearFormat = GL_RGBA8;
        break;

      case VK_FORMAT_R8G8B8A8_SNORM:
        if (main || f.textureSnorm) {
          color(GL_RGBA8_SNORM, GL_RGBA, GL_BYTE);
        } else {
          color(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
          r.biasedBits = 8;
        }
        break;

      case VK_FORMAT_B5G6R5_UNORM_PACK16:
        color(GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5_REV);
        break;

      case VK_FORMAT_R5G6B5_UNORM_PACK16:
        color(GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5);
        break;

      case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
        color(GL_RGB5_A1, GL_BGRA, GL_UNSIGNED_SHORT_1_5_5_5_REV);
        break;

      case VK_FORMAT_B5G5R5A1_UNORM_PACK16:
        color(GL_RGB5_A1, GL_BGRA, GL_UNSIGNED_SHORT_5_5_5_1);
        break;

      case VK_FORMAT_R5G5B5A1_UNORM_PACK16:
        color(GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1);
        break;

      case VK_FORMAT_A4R4G4B4_UNORM_PACK16_EXT:
        color(GL_RGBA4, GL_BGRA, GL_UNSIGNED_SHORT_4_4_4_4_REV);
        break;

      case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
        color(GL_RGBA4, GL_BGRA, GL_UNSIGNED_SHORT_4_4_4_4);
        break;

      case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        color(GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV);
        break;

      case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
        color(GL_RGB10_A2, GL_BGRA, GL_UNSIGNED_INT_2_10_10_10_REV);
        break;

      case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
        if (main) color(GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV);
        break;

      case VK_FORMAT_R8_UNORM:
        if (f.textureRg) color(GL_R8, GL_RED, GL_UNSIGNED_BYTE);
        else             luminance(GL_LUMINANCE8, GL_LUMINANCE, GL_UNSIGNED_BYTE);
        break;

      case VK_FORMAT_R8_SRGB:
        // Without the extension there is no way to decode, so not supported
        if (f.textureRg && f.textureSrgbR8) {
          color(GL_SR8_EXT, GL_RED, GL_UNSIGNED_BYTE);
          r.linearFormat = GL_R8;
        }
        break;

      case VK_FORMAT_R8G8_SRGB:
        if (f.textureRg && f.textureSrgbRG8) {
          color(GL_SRG8_EXT, GL_RG, GL_UNSIGNED_BYTE);
          r.linearFormat = GL_RG8;
        }
        break;

      case VK_FORMAT_R8_SNORM:
        if (main || f.textureSnorm) {
          color(GL_R8_SNORM, GL_RED, GL_BYTE);
        } else {
          if (f.textureRg) color(GL_R8, GL_RED, GL_UNSIGNED_BYTE);
          else             luminance(GL_LUMINANCE8, GL_LUMINANCE, GL_UNSIGNED_BYTE);
          r.biasedBits = 8;
        }
        break;

      case VK_FORMAT_R16_SNORM:
        if (main || f.textureSnorm) {
          color(GL_R16_SNORM, GL_RED, GL_SHORT);
        } else {
          if (f.textureRg) color(GL_R16, GL_RED, GL_UNSIGNED_SHORT);
          else             luminance(GL_LUMINANCE16, GL_LUMINANCE, GL_UNSIGNED_SHORT);
          r.biasedBits = 16;
        }
        break;

      case VK_FORMAT_E5B9G9R9_UFLOAT_PACK32:
        if (main) color(GL_RGB9_E5, GL_RGB, GL_UNSIGNED_INT_5_9_9_9_REV);
        break;

      case VK_FORMAT_R8G8_UNORM:
        if (f.textureRg) color(GL_RG8, GL_RG, GL_UNSIGNED_BYTE);
        else             luminance(GL_LUMINANCE8_ALPHA8, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE);
        break;

      case VK_FORMAT_R8G8_SNORM:
        if (main || f.textureSnorm) {
          color(GL_RG8_SNORM, GL_RG, GL_BYTE);
        } else {
          if (f.textureRg) color(GL_RG8, GL_RG, GL_UNSIGNED_BYTE);
          else             luminance(GL_LUMINANCE8_ALPHA8, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE);
          r.biasedBits = 8;
        }
        break;

      case VK_FORMAT_R16_UNORM:
        if (f.textureRg) color(GL_R16, GL_RED, GL_UNSIGNED_SHORT);
        else             luminance(GL_LUMINANCE16, GL_LUMINANCE, GL_UNSIGNED_SHORT);
        break;

      case VK_FORMAT_R16_SFLOAT:
        if (f.textureRg && f.textureFloat) color(GL_R16F, GL_RED, GL_HALF_FLOAT);
        else if (f.textureFloat)           luminance(GL_LUMINANCE16F_ARB, GL_LUMINANCE, GL_HALF_FLOAT);
        break;

      case VK_FORMAT_R16G16_UNORM:
        if (f.textureRg) color(GL_RG16, GL_RG, GL_UNSIGNED_SHORT);
        else             luminance(GL_LUMINANCE16_ALPHA16, GL_LUMINANCE_ALPHA, GL_UNSIGNED_SHORT);
        break;

      case VK_FORMAT_R16G16_SNORM:
        if (main || f.textureSnorm) {
          color(GL_RG16_SNORM, GL_RG, GL_SHORT);
        } else {
          if (f.textureRg) color(GL_RG16, GL_RG, GL_UNSIGNED_SHORT);
          else             luminance(GL_LUMINANCE16_ALPHA16, GL_LUMINANCE_ALPHA, GL_UNSIGNED_SHORT);
          r.biasedBits = 16;
        }
        break;

      case VK_FORMAT_R16G16_SFLOAT:
        if (f.textureRg && f.textureFloat) color(GL_RG16F, GL_RG, GL_HALF_FLOAT);
        else if (f.textureFloat)           luminance(GL_LUMINANCE_ALPHA16F_ARB, GL_LUMINANCE_ALPHA, GL_HALF_FLOAT);
        break;

      case VK_FORMAT_R16G16B16A16_UNORM:
        color(GL_RGBA16, GL_RGBA, GL_UNSIGNED_SHORT);
        break;

      case VK_FORMAT_R16G16B16A16_SNORM:
        if (main || f.textureSnorm) {
          color(GL_RGBA16_SNORM, GL_RGBA, GL_SHORT);
        } else {
          color(GL_RGBA16, GL_RGBA, GL_UNSIGNED_SHORT);
          r.biasedBits = 16;
        }
        break;

      case VK_FORMAT_R16G16B16A16_SFLOAT:
        if (f.textureFloat) color(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
        break;

      case VK_FORMAT_R32_SFLOAT:
        if (f.textureRg && f.textureFloat) color(GL_R32F, GL_RED, GL_FLOAT);
        else if (f.textureFloat)           luminance(GL_LUMINANCE32F_ARB, GL_LUMINANCE, GL_FLOAT);
        break;

      case VK_FORMAT_R32G32_SFLOAT:
        if (f.textureRg && f.textureFloat) color(GL_RG32F, GL_RG, GL_FLOAT);
        else if (f.textureFloat)           luminance(GL_LUMINANCE_ALPHA32F_ARB, GL_LUMINANCE_ALPHA, GL_FLOAT);
        break;

      case VK_FORMAT_R32G32B32_SFLOAT:
        if (f.textureFloat) color(GL_RGB32F, GL_RGB, GL_FLOAT);
        break;

      case VK_FORMAT_R32G32B32A32_SFLOAT:
        if (f.textureFloat) color(GL_RGBA32F, GL_RGBA, GL_FLOAT);
        break;

      case VK_FORMAT_R32_UINT:
        if (main) {
          color(GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT);
          r.integer = true;
        }
        break;

      case VK_FORMAT_R16_UINT:
        if (main) {
          color(GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT);
          r.integer = true;
        }
        break;

      case VK_FORMAT_R8_UINT:
        if (main) {
          color(GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE);
          r.integer = true;
        }
        break;

      // Integer textures are core since GL 3.0, so every Main mode
      // driver has them. Legacy mode is D3D9 only, which has none.
      case VK_FORMAT_R8_SINT:             if (main) { color(GL_R8I,       GL_RED_INTEGER,  GL_BYTE);           r.integer = true; } break;
      case VK_FORMAT_R8G8_UINT:           if (main) { color(GL_RG8UI,     GL_RG_INTEGER,   GL_UNSIGNED_BYTE);  r.integer = true; } break;
      case VK_FORMAT_R8G8_SINT:           if (main) { color(GL_RG8I,      GL_RG_INTEGER,   GL_BYTE);           r.integer = true; } break;
      case VK_FORMAT_R8G8B8A8_UINT:       if (main) { color(GL_RGBA8UI,   GL_RGBA_INTEGER, GL_UNSIGNED_BYTE);  r.integer = true; } break;
      case VK_FORMAT_R8G8B8A8_SINT:       if (main) { color(GL_RGBA8I,    GL_RGBA_INTEGER, GL_BYTE);           r.integer = true; } break;
      case VK_FORMAT_R16_SINT:            if (main) { color(GL_R16I,      GL_RED_INTEGER,  GL_SHORT);          r.integer = true; } break;
      case VK_FORMAT_R16G16_UINT:         if (main) { color(GL_RG16UI,    GL_RG_INTEGER,   GL_UNSIGNED_SHORT); r.integer = true; } break;
      case VK_FORMAT_R16G16_SINT:         if (main) { color(GL_RG16I,     GL_RG_INTEGER,   GL_SHORT);          r.integer = true; } break;
      case VK_FORMAT_R16G16B16A16_UINT:   if (main) { color(GL_RGBA16UI,  GL_RGBA_INTEGER, GL_UNSIGNED_SHORT); r.integer = true; } break;
      case VK_FORMAT_R16G16B16A16_SINT:   if (main) { color(GL_RGBA16I,   GL_RGBA_INTEGER, GL_SHORT);          r.integer = true; } break;
      case VK_FORMAT_R32_SINT:            if (main) { color(GL_R32I,      GL_RED_INTEGER,  GL_INT);            r.integer = true; } break;
      case VK_FORMAT_R32G32_UINT:         if (main) { color(GL_RG32UI,    GL_RG_INTEGER,   GL_UNSIGNED_INT);   r.integer = true; } break;
      case VK_FORMAT_R32G32_SINT:         if (main) { color(GL_RG32I,     GL_RG_INTEGER,   GL_INT);            r.integer = true; } break;
      case VK_FORMAT_R32G32B32_UINT:      if (main) { color(GL_RGB32UI,   GL_RGB_INTEGER,  GL_UNSIGNED_INT);   r.integer = true; } break;
      case VK_FORMAT_R32G32B32_SINT:      if (main) { color(GL_RGB32I,    GL_RGB_INTEGER,  GL_INT);            r.integer = true; } break;
      case VK_FORMAT_R32G32B32A32_UINT:   if (main) { color(GL_RGBA32UI,  GL_RGBA_INTEGER, GL_UNSIGNED_INT);   r.integer = true; } break;
      case VK_FORMAT_R32G32B32A32_SINT:   if (main) { color(GL_RGBA32I,   GL_RGBA_INTEGER, GL_INT);            r.integer = true; } break;

      // GL 3.3, ARB_texture_rgb10_a2ui
      case VK_FORMAT_A2B10G10R10_UINT_PACK32:
        if (main) {
          color(GL_RGB10_A2UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT_2_10_10_10_REV);
          r.integer = true;
        }
        break;

      case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
        if (f.textureCompressionS3tc) compressed(GL_COMPRESSED_RGBA_S3TC_DXT1_EXT);
        break;

      case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
        if (f.textureCompressionS3tc) compressed(GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT);
        r.linearFormat = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
        break;

      case VK_FORMAT_BC2_UNORM_BLOCK:
        if (f.textureCompressionS3tc) compressed(GL_COMPRESSED_RGBA_S3TC_DXT3_EXT);
        break;

      case VK_FORMAT_BC2_SRGB_BLOCK:
        if (f.textureCompressionS3tc) compressed(GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT);
        r.linearFormat = GL_COMPRESSED_RGBA_S3TC_DXT3_EXT;
        break;

      case VK_FORMAT_BC3_UNORM_BLOCK:
        if (f.textureCompressionS3tc) compressed(GL_COMPRESSED_RGBA_S3TC_DXT5_EXT);
        break;

      case VK_FORMAT_BC3_SRGB_BLOCK:
        if (f.textureCompressionS3tc) compressed(GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT);
        r.linearFormat = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
        break;

      case VK_FORMAT_BC4_UNORM_BLOCK:
        if (f.textureCompressionRgtc) compressed(GL_COMPRESSED_RED_RGTC1);
        break;

      case VK_FORMAT_BC5_UNORM_BLOCK:
        if (f.textureCompressionRgtc) compressed(GL_COMPRESSED_RG_RGTC2);
        break;

      case VK_FORMAT_BC4_SNORM_BLOCK:
        if (f.textureCompressionRgtc) compressed(GL_COMPRESSED_SIGNED_RED_RGTC1);
        break;

      case VK_FORMAT_BC5_SNORM_BLOCK:
        if (f.textureCompressionRgtc) compressed(GL_COMPRESSED_SIGNED_RG_RGTC2);
        break;

      case VK_FORMAT_BC6H_UFLOAT_BLOCK:
        if (f.textureCompressionBptc) compressed(GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT);
        break;

      case VK_FORMAT_BC6H_SFLOAT_BLOCK:
        if (f.textureCompressionBptc) compressed(GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT);
        break;

      case VK_FORMAT_BC7_UNORM_BLOCK:
        if (f.textureCompressionBptc) compressed(GL_COMPRESSED_RGBA_BPTC_UNORM);
        break;

      case VK_FORMAT_BC7_SRGB_BLOCK:
        if (f.textureCompressionBptc) compressed(GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM);
        r.linearFormat = GL_COMPRESSED_RGBA_BPTC_UNORM;
        break;

      case VK_FORMAT_D16_UNORM:
        depth(GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT);
        break;

      case VK_FORMAT_X8_D24_UNORM_PACK32:
        depth(GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT);
        break;

      case VK_FORMAT_D16_UNORM_S8_UINT:
      case VK_FORMAT_D24_UNORM_S8_UINT:
        if (f.packedDepthStencil) depth(GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8);
        break;

      case VK_FORMAT_D32_SFLOAT:
        if (f.depthBufferFloat) depth(GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT);
        break;

      case VK_FORMAT_D32_SFLOAT_S8_UINT:
        if (f.depthBufferFloat) depth(GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV);
        break;

      case VK_FORMAT_S8_UINT:
        if (f.packedDepthStencil) depth(GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8);
        break;

      default:
        break;
    }

    return r;
  }


  VertexFormatInfo lookupVertexFormat(const Functions& gl, VkFormat format) {
    VertexFormatInfo r;

    auto set = [&r] (GLint size, GLenum type, GLboolean normalized, bool integer = false) {
      r.size = size;
      r.type = type;
      r.normalized = normalized;
      r.integer = integer;
    };

    // Integer attributes need glVertexAttribIPointer, GL 3.0
    bool integer = gl.glVertexAttribIPointer != nullptr;

    switch (format) {
      case VK_FORMAT_R32_SFLOAT:                  set(1, GL_FLOAT, GL_FALSE); break;
      case VK_FORMAT_R32G32_SFLOAT:               set(2, GL_FLOAT, GL_FALSE); break;
      case VK_FORMAT_R32G32B32_SFLOAT:            set(3, GL_FLOAT, GL_FALSE); break;
      case VK_FORMAT_R32G32B32A32_SFLOAT:         set(4, GL_FLOAT, GL_FALSE); break;
      case VK_FORMAT_R16_SFLOAT:                  set(1, GL_HALF_FLOAT, GL_FALSE); break;
      case VK_FORMAT_R16G16_SFLOAT:               set(2, GL_HALF_FLOAT, GL_FALSE); break;
      case VK_FORMAT_R16G16B16A16_SFLOAT:         set(4, GL_HALF_FLOAT, GL_FALSE); break;

      case VK_FORMAT_R8_UNORM:                    set(1, GL_UNSIGNED_BYTE, GL_TRUE); break;
      case VK_FORMAT_R8G8_UNORM:                  set(2, GL_UNSIGNED_BYTE, GL_TRUE); break;
      case VK_FORMAT_R8G8B8A8_UNORM:              set(4, GL_UNSIGNED_BYTE, GL_TRUE); break;
      case VK_FORMAT_R8_SNORM:                    set(1, GL_BYTE, GL_TRUE); break;
      case VK_FORMAT_R8G8_SNORM:                  set(2, GL_BYTE, GL_TRUE); break;
      case VK_FORMAT_R8G8B8A8_SNORM:              set(4, GL_BYTE, GL_TRUE); break;
      case VK_FORMAT_R8_USCALED:                  set(1, GL_UNSIGNED_BYTE, GL_FALSE); break;
      case VK_FORMAT_R8G8_USCALED:                set(2, GL_UNSIGNED_BYTE, GL_FALSE); break;
      case VK_FORMAT_R8G8B8A8_USCALED:            set(4, GL_UNSIGNED_BYTE, GL_FALSE); break;
      case VK_FORMAT_R8_SSCALED:                  set(1, GL_BYTE, GL_FALSE); break;
      case VK_FORMAT_R8G8_SSCALED:                set(2, GL_BYTE, GL_FALSE); break;
      case VK_FORMAT_R8G8B8A8_SSCALED:            set(4, GL_BYTE, GL_FALSE); break;
      case VK_FORMAT_B8G8R8A8_UNORM:              set(4, GL_UNSIGNED_BYTE, GL_TRUE); r.bgra = true; break;

      case VK_FORMAT_R16_UNORM:                   set(1, GL_UNSIGNED_SHORT, GL_TRUE); break;
      case VK_FORMAT_R16G16_UNORM:                set(2, GL_UNSIGNED_SHORT, GL_TRUE); break;
      case VK_FORMAT_R16G16B16A16_UNORM:          set(4, GL_UNSIGNED_SHORT, GL_TRUE); break;
      case VK_FORMAT_R16_SNORM:                   set(1, GL_SHORT, GL_TRUE); break;
      case VK_FORMAT_R16G16_SNORM:                set(2, GL_SHORT, GL_TRUE); break;
      case VK_FORMAT_R16G16B16A16_SNORM:          set(4, GL_SHORT, GL_TRUE); break;
      case VK_FORMAT_R16_USCALED:                 set(1, GL_UNSIGNED_SHORT, GL_FALSE); break;
      case VK_FORMAT_R16G16_USCALED:              set(2, GL_UNSIGNED_SHORT, GL_FALSE); break;
      case VK_FORMAT_R16G16B16A16_USCALED:        set(4, GL_UNSIGNED_SHORT, GL_FALSE); break;
      case VK_FORMAT_R16_SSCALED:                 set(1, GL_SHORT, GL_FALSE); break;
      case VK_FORMAT_R16G16_SSCALED:              set(2, GL_SHORT, GL_FALSE); break;
      case VK_FORMAT_R16G16B16A16_SSCALED:        set(4, GL_SHORT, GL_FALSE); break;

      case VK_FORMAT_A2B10G10R10_UNORM_PACK32:    set(4, GL_UNSIGNED_INT_2_10_10_10_REV, GL_TRUE); break;
      case VK_FORMAT_A2B10G10R10_SNORM_PACK32:    set(4, GL_INT_2_10_10_10_REV, GL_TRUE); break;
      case VK_FORMAT_A2B10G10R10_USCALED_PACK32:  set(4, GL_UNSIGNED_INT_2_10_10_10_REV, GL_FALSE); break;
      case VK_FORMAT_A2B10G10R10_SSCALED_PACK32:  set(4, GL_INT_2_10_10_10_REV, GL_FALSE); break;

      case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
        if (gl.features.vertexType10f11f11f) set(3, GL_UNSIGNED_INT_10F_11F_11F_REV, GL_FALSE);
        break;

      case VK_FORMAT_R8_UINT:                     if (integer) set(1, GL_UNSIGNED_BYTE,  GL_FALSE, true); break;
      case VK_FORMAT_R8G8_UINT:                   if (integer) set(2, GL_UNSIGNED_BYTE,  GL_FALSE, true); break;
      case VK_FORMAT_R8G8B8A8_UINT:               if (integer) set(4, GL_UNSIGNED_BYTE,  GL_FALSE, true); break;
      case VK_FORMAT_R8_SINT:                     if (integer) set(1, GL_BYTE,           GL_FALSE, true); break;
      case VK_FORMAT_R8G8_SINT:                   if (integer) set(2, GL_BYTE,           GL_FALSE, true); break;
      case VK_FORMAT_R8G8B8A8_SINT:               if (integer) set(4, GL_BYTE,           GL_FALSE, true); break;
      case VK_FORMAT_R16_UINT:                    if (integer) set(1, GL_UNSIGNED_SHORT, GL_FALSE, true); break;
      case VK_FORMAT_R16G16_UINT:                 if (integer) set(2, GL_UNSIGNED_SHORT, GL_FALSE, true); break;
      case VK_FORMAT_R16G16B16A16_UINT:           if (integer) set(4, GL_UNSIGNED_SHORT, GL_FALSE, true); break;
      case VK_FORMAT_R16_SINT:                    if (integer) set(1, GL_SHORT,          GL_FALSE, true); break;
      case VK_FORMAT_R16G16_SINT:                 if (integer) set(2, GL_SHORT,          GL_FALSE, true); break;
      case VK_FORMAT_R16G16B16A16_SINT:           if (integer) set(4, GL_SHORT,          GL_FALSE, true); break;
      case VK_FORMAT_R32_UINT:                    if (integer) set(1, GL_UNSIGNED_INT,   GL_FALSE, true); break;
      case VK_FORMAT_R32G32_UINT:                 if (integer) set(2, GL_UNSIGNED_INT,   GL_FALSE, true); break;
      case VK_FORMAT_R32G32B32_UINT:              if (integer) set(3, GL_UNSIGNED_INT,   GL_FALSE, true); break;
      case VK_FORMAT_R32G32B32A32_UINT:           if (integer) set(4, GL_UNSIGNED_INT,   GL_FALSE, true); break;
      case VK_FORMAT_R32_SINT:                    if (integer) set(1, GL_INT,            GL_FALSE, true); break;
      case VK_FORMAT_R32G32_SINT:                 if (integer) set(2, GL_INT,            GL_FALSE, true); break;
      case VK_FORMAT_R32G32B32_SINT:              if (integer) set(3, GL_INT,            GL_FALSE, true); break;
      case VK_FORMAT_R32G32B32A32_SINT:           if (integer) set(4, GL_INT,            GL_FALSE, true); break;

      // GL has no packed integer attributes, VertexAttribIPointer
      // rejects GL_UNSIGNED_INT_2_10_10_10_REV (GL 4.6 section 10.3.1)
      default:
        break;
    }

    return r;
  }


  bool isFormatRenderable(const Functions& gl, VkFormat format) {
    FormatInfo info = lookupFormat(gl, format);

    // Biased signed storage reads back right, but blending and
    // clears would work on the unsigned values
    if (!info.internalFormat || info.compressed || info.biasedBits)
      return false;

    switch (info.internalFormat) {
      // Optional in core GL, see Features::renderSnorm
      case GL_RGBA8_SNORM:
      case GL_RG8_SNORM:
      case GL_R8_SNORM:
      case GL_RG16_SNORM:
      case GL_RGBA16_SNORM:
      case GL_R16_SNORM:
        return gl.features.renderSnorm;

      // Not color renderable in GL (GL 4.6 table 8.12)
      case GL_LUMINANCE8:
      case GL_LUMINANCE8_ALPHA8:
      case GL_LUMINANCE16:
      case GL_LUMINANCE32F_ARB:
      case GL_LUMINANCE16_ALPHA16:
      case GL_LUMINANCE16F_ARB:
      case GL_LUMINANCE_ALPHA16F_ARB:
      case GL_LUMINANCE_ALPHA32F_ARB:
      case GL_RGB9_E5:
      case GL_RGB32F:
      case GL_RGB32UI:
      case GL_RGB32I:
      case GL_SR8_EXT:
      case GL_SRG8_EXT:
        return false;

      case GL_RGBA16F:
      case GL_RGBA32F:
      case GL_RG16F:
      case GL_RG32F:
      case GL_R16F:
      case GL_R32F:
        return gl.mode == Mode::Main || gl.hasExtension("GL_ARB_color_buffer_float");

      default:
        return true;
    }
  }


  GLenum storageImageFormat(const Functions& gl, VkFormat format, bool buffer) {
    FormatInfo info = lookupFormat(gl, format);

    if (buffer && info.format == GL_BGRA && info.internalFormat == GL_RGBA8)
      return GL_BGRA;

    // Images cannot be sRGB, store the raw values
    return info.internalFormat == GL_SRGB8_ALPHA8 ? GLenum(GL_RGBA8) : info.internalFormat;
  }


  bool isFormatStorage(const Functions& gl, VkFormat format) {
    FormatInfo info = lookupFormat(gl, format);

    if (!gl.features.imageLoadStore || !info.internalFormat || info.compressed || info.depthStencil)
      return false;

    // Image unit formats, GL 4.6 table 8.26, which has no sRGB. Like
    // Vulkan drivers, sRGB images take storage only through a linear
    // view, see bindStorageImage.
    switch (info.internalFormat) {
      case GL_RGBA32F: case GL_RGBA16F: case GL_RG32F: case GL_RG16F: case GL_R11F_G11F_B10F:
      case GL_R32F: case GL_R16F:
      case GL_RGBA32UI: case GL_RGBA16UI: case GL_RGB10_A2UI: case GL_RGBA8UI:
      case GL_RG32UI: case GL_RG16UI: case GL_RG8UI: case GL_R32UI: case GL_R16UI: case GL_R8UI:
      case GL_RGBA32I: case GL_RGBA16I: case GL_RGBA8I: case GL_RG32I: case GL_RG16I: case GL_RG8I:
      case GL_R32I: case GL_R16I: case GL_R8I:
      case GL_RGBA16: case GL_RGB10_A2: case GL_RGBA8: case GL_RG16: case GL_RG8: case GL_R16: case GL_R8:
      case GL_RGBA16_SNORM: case GL_RGBA8_SNORM: case GL_RG16_SNORM: case GL_RG8_SNORM:
      case GL_R16_SNORM: case GL_R8_SNORM:
        return true;

      default:
        return false;
    }
  }


  GLenum texelBufferFormat(const FormatInfo& info, TexelConversion& conversion) {
    conversion = TexelConversion::None;

    // Packed formats are read as their bytes, which keeps every bit
    if (info.format == GL_BGRA) {
      if (info.internalFormat != GL_RGBA8)
        return GL_NONE;

      conversion = TexelConversion::Bgra8;
      return GL_RGBA8;
    }

    switch (info.internalFormat) {
      case GL_R8_SNORM:       conversion = TexelConversion::Snorm8;    return GL_R8;
      case GL_RG8_SNORM:      conversion = TexelConversion::Snorm8;    return GL_RG8;
      case GL_RGBA8_SNORM:    conversion = TexelConversion::Snorm8;    return GL_RGBA8;
      case GL_R16_SNORM:      conversion = TexelConversion::Snorm16;   return GL_R16;
      case GL_RG16_SNORM:     conversion = TexelConversion::Snorm16;   return GL_RG16;
      case GL_RGBA16_SNORM:   conversion = TexelConversion::Snorm16;   return GL_RGBA16;
      case GL_RGB10_A2:       conversion = TexelConversion::Rgb10a2;   return GL_RGBA8;
      case GL_R11F_G11F_B10F: conversion = TexelConversion::Rg11b10f;  return GL_RGBA8;
      case GL_RGB10_A2UI:     conversion = TexelConversion::Rgb10a2ui; return GL_RGBA8UI;
      default: return info.internalFormat;
    }
  }


  bool isFormatTexelBuffer(const Functions& gl, VkFormat format) {
    FormatInfo info = lookupFormat(gl, format);

    if (gl.mode != Mode::Main || !info.internalFormat || info.compressed || info.depthStencil)
      return false;

    // Texture buffer formats, GL 4.6 table 8.16. RGB32 needs GL 4.0.
    TexelConversion conversion;

    switch (texelBufferFormat(info, conversion)) {
      case GL_R8: case GL_R16: case GL_R16F: case GL_R32F:
      case GL_R8I: case GL_R16I: case GL_R32I: case GL_R8UI: case GL_R16UI: case GL_R32UI:
      case GL_RG8: case GL_RG16: case GL_RG16F: case GL_RG32F:
      case GL_RG8I: case GL_RG16I: case GL_RG32I: case GL_RG8UI: case GL_RG16UI: case GL_RG32UI:
      case GL_RGBA8: case GL_RGBA16: case GL_RGBA16F: case GL_RGBA32F:
      case GL_RGBA8I: case GL_RGBA16I: case GL_RGBA32I: case GL_RGBA8UI: case GL_RGBA16UI: case GL_RGBA32UI:
        return true;

      case GL_RGB32F: case GL_RGB32I: case GL_RGB32UI:
        return gl.hasVersion(4, 0) || gl.hasExtension("GL_ARB_texture_buffer_object_rgb32");

      default:
        return false;
    }
  }


  bool isFormatFilterable(const Functions& gl, VkFormat format) {
    FormatInfo info = lookupFormat(gl, format);

    if (!info.internalFormat || info.integer)
      return false;

    // Float32 filtering is optional on GL 3.3 hardware.
    switch (info.internalFormat) {
      case GL_RGBA32F:
      case GL_RGB32F:
      case GL_RG32F:
      case GL_R32F:
      case GL_LUMINANCE32F_ARB:
      case GL_LUMINANCE_ALPHA32F_ARB:
        return gl.mode == Mode::Main;

      default:
        return true;
    }
  }


  VkFormat planeFormat(VkFormat format, uint32_t plane) {
    switch (format) {
      case VK_FORMAT_G8_B8R8_2PLANE_420_UNORM:
        return plane ? VK_FORMAT_R8G8_UNORM : VK_FORMAT_R8_UNORM;

      default:
        return VK_FORMAT_UNDEFINED;
    }
  }


  GLint mapSwizzle(const FormatInfo& format, VkComponentSwizzle swizzle, uint32_t index) {
    switch (swizzle) {
      case VK_COMPONENT_SWIZZLE_ZERO: return GL_ZERO;
      case VK_COMPONENT_SWIZZLE_ONE:  return GL_ONE;
      case VK_COMPONENT_SWIZZLE_R:    return format.channels[0];
      case VK_COMPONENT_SWIZZLE_G:    return format.channels[1];
      case VK_COMPONENT_SWIZZLE_B:    return format.channels[2];
      case VK_COMPONENT_SWIZZLE_A:    return format.channels[3];
      default:                        return format.channels[index];
    }
  }


  void signScaleBias(const FormatInfo& format, float& scale, float& bias) {
    // Biased storage holds s + 2^(n-1), normalized by 2^n - 1, and the
    // signed value is s / (2^(n-1) - 1). Linear in the stored value, so
    // filtering before the conversion gives the same result.
    if (format.biasedBits) {
      float range = float((1u << format.biasedBits) - 1u);
      float half = float(1u << (format.biasedBits - 1u));
      scale = range / (half - 1.0f);
      bias = -half / (half - 1.0f);
    } else {
      scale = 1.0f;
      bias = 0.0f;
    }
  }


  void flipSignBits(uint32_t bits, bool toStorage, void* data, size_t count) {
    if (bits == 8) {
      auto v = reinterpret_cast<uint8_t*>(data);

      for (size_t i = 0; i < count; i++) {
        if (toStorage && v[i] == 0x80u)
          v[i] = 0x81u;
        v[i] ^= 0x80u;
      }
    } else if (bits == 16) {
      auto v = reinterpret_cast<uint16_t*>(data);

      for (size_t i = 0; i < count; i++) {
        if (toStorage && v[i] == 0x8000u)
          v[i] = 0x8001u;
        v[i] ^= 0x8000u;
      }
    }
  }

}

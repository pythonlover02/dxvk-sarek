#include <algorithm>
#include <cstring>

#include "dxgl_bcdec.h"

namespace dxvk::gl {

  // Block layouts follow the Khronos Data Format Specification,
  // section 21 (S3TC) and 22 (RGTC), which match D3D BC1 to BC5.

  static uint32_t read16(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8);
  }


  static uint32_t read32(const uint8_t* p) {
    return read16(p) | (read16(p + 2) << 16);
  }


  static void decodeColors(const uint8_t* block, bool allowAlpha, uint8_t out[16][4]) {
    uint32_t c[2] = { read16(block), read16(block + 2) };
    uint8_t palette[4][4];

    for (uint32_t i = 0; i < 2; i++) {
      uint32_t r = (c[i] >> 11) & 0x1f;
      uint32_t g = (c[i] >>  5) & 0x3f;
      uint32_t b = (c[i] >>  0) & 0x1f;

      palette[i][0] = uint8_t((r << 3) | (r >> 2));
      palette[i][1] = uint8_t((g << 2) | (g >> 4));
      palette[i][2] = uint8_t((b << 3) | (b >> 2));
      palette[i][3] = 255;
    }

    // BC2 and BC3 always use four colours, BC1 only if c0 > c1
    bool fourColors = !allowAlpha || c[0] > c[1];

    for (uint32_t ch = 0; ch < 3; ch++) {
      uint32_t a = palette[0][ch];
      uint32_t b = palette[1][ch];

      if (fourColors) {
        palette[2][ch] = uint8_t((2 * a + b + 1) / 3);
        palette[3][ch] = uint8_t((a + 2 * b + 1) / 3);
      } else {
        palette[2][ch] = uint8_t((a + b + 1) / 2);
        palette[3][ch] = 0;
      }
    }

    palette[2][3] = 255;
    palette[3][3] = fourColors ? 255 : 0;

    uint32_t indices = read32(block + 4);

    for (uint32_t i = 0; i < 16; i++)
      std::memcpy(out[i], palette[(indices >> (2 * i)) & 3], 4);
  }


  static void decodeUnsignedChannel(const uint8_t* block, uint8_t out[16]) {
    uint32_t a0 = block[0];
    uint32_t a1 = block[1];
    uint8_t palette[8];

    palette[0] = uint8_t(a0);
    palette[1] = uint8_t(a1);

    if (a0 > a1) {
      for (uint32_t i = 1; i < 7; i++)
        palette[i + 1] = uint8_t(((7 - i) * a0 + i * a1 + 3) / 7);
    } else {
      for (uint32_t i = 1; i < 5; i++)
        palette[i + 1] = uint8_t(((5 - i) * a0 + i * a1 + 2) / 5);

      palette[6] = 0;
      palette[7] = 255;
    }

    uint64_t indices = 0;

    for (uint32_t i = 0; i < 6; i++)
      indices |= uint64_t(block[2 + i]) << (8 * i);

    for (uint32_t i = 0; i < 16; i++)
      out[i] = palette[(indices >> (3 * i)) & 7];
  }


  static int32_t roundDiv(int32_t value, int32_t divisor) {
    return value >= 0
      ? (value + divisor / 2) / divisor
      : -((-value + divisor / 2) / divisor);
  }


  static void decodeSignedChannel(const uint8_t* block, int8_t out[16]) {
    // -128 is the same value as -127 in SNORM formats
    int32_t a0 = std::max(int32_t(int8_t(block[0])), -127);
    int32_t a1 = std::max(int32_t(int8_t(block[1])), -127);
    int8_t palette[8];

    palette[0] = int8_t(a0);
    palette[1] = int8_t(a1);

    if (a0 > a1) {
      for (int32_t i = 1; i < 7; i++)
        palette[i + 1] = int8_t(roundDiv((7 - i) * a0 + i * a1, 7));
    } else {
      for (int32_t i = 1; i < 5; i++)
        palette[i + 1] = int8_t(roundDiv((5 - i) * a0 + i * a1, 5));

      palette[6] = -127;
      palette[7] = 127;
    }

    uint64_t indices = 0;

    for (uint32_t i = 0; i < 6; i++)
      indices |= uint64_t(block[2 + i]) << (8 * i);

    for (uint32_t i = 0; i < 16; i++)
      out[i] = palette[(indices >> (3 * i)) & 7];
  }


  bool isDecodableFormat(VkFormat format) {
    return decodedFormat(format) != VK_FORMAT_UNDEFINED;
  }


  VkFormat decodedFormat(VkFormat format) {
    switch (format) {
      case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
      case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
      case VK_FORMAT_BC2_UNORM_BLOCK:
      case VK_FORMAT_BC3_UNORM_BLOCK:
        return VK_FORMAT_R8G8B8A8_UNORM;

      case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
      case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
      case VK_FORMAT_BC2_SRGB_BLOCK:
      case VK_FORMAT_BC3_SRGB_BLOCK:
        return VK_FORMAT_R8G8B8A8_SRGB;

      case VK_FORMAT_BC4_UNORM_BLOCK: return VK_FORMAT_R8_UNORM;
      case VK_FORMAT_BC4_SNORM_BLOCK: return VK_FORMAT_R8_SNORM;
      case VK_FORMAT_BC5_UNORM_BLOCK: return VK_FORMAT_R8G8_UNORM;
      case VK_FORMAT_BC5_SNORM_BLOCK: return VK_FORMAT_R8G8_SNORM;

      default:
        return VK_FORMAT_UNDEFINED;
    }
  }


  void decodeBlocks(
          VkFormat              format,
    const void*                 src,
          size_t                srcRowPitch,
          uint32_t              blocksX,
          uint32_t              blocksY,
          void*                 dst,
          size_t                dstRowPitch) {
    bool rgbOnly = format == VK_FORMAT_BC1_RGB_UNORM_BLOCK
                || format == VK_FORMAT_BC1_RGB_SRGB_BLOCK;

    for (uint32_t by = 0; by < blocksY; by++) {
      const uint8_t* row = reinterpret_cast<const uint8_t*>(src) + by * srcRowPitch;

      for (uint32_t bx = 0; bx < blocksX; bx++) {
        // Texels of one block, row by row
        uint8_t texels[16][4] = { };
        uint32_t texelSize = 4;

        switch (format) {
          case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
          case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
          case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
          case VK_FORMAT_BC1_RGBA_SRGB_BLOCK: {
            const uint8_t* block = row + bx * 8;
            decodeColors(block, true, texels);

            // The RGB variants have no transparent black
            if (rgbOnly) {
              for (uint32_t i = 0; i < 16; i++)
                texels[i][3] = 255;
            }
          } break;

          case VK_FORMAT_BC2_UNORM_BLOCK:
          case VK_FORMAT_BC2_SRGB_BLOCK: {
            const uint8_t* block = row + bx * 16;
            decodeColors(block + 8, false, texels);

            for (uint32_t i = 0; i < 16; i++) {
              uint32_t a = (block[i / 2] >> (4 * (i & 1))) & 0xf;
              texels[i][3] = uint8_t(a | (a << 4));
            }
          } break;

          case VK_FORMAT_BC3_UNORM_BLOCK:
          case VK_FORMAT_BC3_SRGB_BLOCK: {
            const uint8_t* block = row + bx * 16;
            uint8_t alpha[16];

            decodeColors(block + 8, false, texels);
            decodeUnsignedChannel(block, alpha);

            for (uint32_t i = 0; i < 16; i++)
              texels[i][3] = alpha[i];
          } break;

          case VK_FORMAT_BC4_UNORM_BLOCK: {
            uint8_t r[16];
            decodeUnsignedChannel(row + bx * 8, r);

            for (uint32_t i = 0; i < 16; i++)
              texels[i][0] = r[i];

            texelSize = 1;
          } break;

          case VK_FORMAT_BC4_SNORM_BLOCK: {
            int8_t r[16];
            decodeSignedChannel(row + bx * 8, r);

            for (uint32_t i = 0; i < 16; i++)
              texels[i][0] = uint8_t(r[i]);

            texelSize = 1;
          } break;

          case VK_FORMAT_BC5_UNORM_BLOCK: {
            uint8_t r[16], g[16];
            decodeUnsignedChannel(row + bx * 16, r);
            decodeUnsignedChannel(row + bx * 16 + 8, g);

            for (uint32_t i = 0; i < 16; i++) {
              texels[i][0] = r[i];
              texels[i][1] = g[i];
            }

            texelSize = 2;
          } break;

          case VK_FORMAT_BC5_SNORM_BLOCK: {
            int8_t r[16], g[16];
            decodeSignedChannel(row + bx * 16, r);
            decodeSignedChannel(row + bx * 16 + 8, g);

            for (uint32_t i = 0; i < 16; i++) {
              texels[i][0] = uint8_t(r[i]);
              texels[i][1] = uint8_t(g[i]);
            }

            texelSize = 2;
          } break;

          default:
            return;
        }

        for (uint32_t y = 0; y < 4; y++) {
          uint8_t* out = reinterpret_cast<uint8_t*>(dst) + (by * 4 + y) * dstRowPitch + bx * 4 * texelSize;

          for (uint32_t x = 0; x < 4; x++)
            std::memcpy(out + x * texelSize, texels[y * 4 + x], texelSize);
        }
      }
    }
  }

}

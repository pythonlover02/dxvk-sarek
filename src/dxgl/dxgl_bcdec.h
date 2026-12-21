#pragma once

#include "dxgl_include.h"

namespace dxvk::gl {

  /**
   * \brief Checks whether a format can be decoded on the CPU
   *
   * GL only allows S3TC and RGTC formats in 2D, 2D array and cube
   * textures (GL 4.6 section 8.7), while Vulkan and D3D also allow
   * them in 3D images. Those images store decoded texels instead.
   */
  bool isDecodableFormat(VkFormat format);

  /**
   * \brief Format the decoded texels of a block format are stored in
   *
   * Four bytes per texel for BC1 to BC3, one or two for BC4 and BC5,
   * signed for the SNORM variants.
   */
  VkFormat decodedFormat(VkFormat format);

  /**
   * \brief Decodes a rectangle of blocks
   *
   * \param [in] format Block format
   * \param [in] src First block
   * \param [in] srcRowPitch Bytes between block rows
   * \param [in] blocksX Blocks per row
   * \param [in] blocksY Block rows
   * \param [out] dst First texel, four rows per block row
   * \param [in] dstRowPitch Bytes between texel rows
   */
  void decodeBlocks(
          VkFormat              format,
    const void*                 src,
          size_t                srcRowPitch,
          uint32_t              blocksX,
          uint32_t              blocksY,
          void*                 dst,
          size_t                dstRowPitch);

}

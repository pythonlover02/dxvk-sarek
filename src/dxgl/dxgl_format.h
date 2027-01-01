#pragma once

#include "dxgl_include.h"

namespace dxvk::gl {

  /**
   * \brief GL representation of a Vulkan format
   */
  struct FormatInfo {
    GLenum internalFormat = 0;
    GLenum format         = 0;
    GLenum type           = 0;
    bool   compressed     = false;
    bool   depthStencil   = false;
    bool   integer        = false;
    GLenum linearFormat   = 0;
    /// GL channel or constant that holds each Vulkan channel, which
    /// differs for the luminance formats used without texture_rg
    GLint  channels[4]    = { GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA };
    /// Bits per component of signed data kept as unsigned with the
    /// sign bit flipped, for drivers without signed normalized formats
    uint32_t biasedBits   = 0;
  };


  /**
   * \brief Vertex attribute format
   */
  struct VertexFormatInfo {
    GLint     size       = 0;
    GLenum    type       = 0;
    GLboolean normalized = GL_FALSE;
    bool      integer    = false;
    bool      bgra       = false;
  };


  FormatInfo lookupFormat(const Functions& gl, VkFormat format);

  /**
   * \brief GL channel or constant a view swizzle component reads
   *
   * Composes the view swizzle with the channels of the format.
   * \param [in] format GL format of the view
   * \param [in] swizzle Swizzle of one component
   * \param [in] index Component the swizzle belongs to
   * \returns \c GL_RED to \c GL_ALPHA, \c GL_ZERO or \c GL_ONE
   */
  GLint mapSwizzle(const FormatInfo& format, VkComponentSwizzle swizzle, uint32_t index);

  /**
   * \brief Scale and bias from sampled biased storage to signed values
   *
   * One and zero for formats that are not biased.
   */
  void signScaleBias(const FormatInfo& format, float& scale, float& bias);

  /**
   * \brief Flips the sign bit of biased signed texels
   *
   * Converts between signed data and its biased unsigned storage, the
   * operation is its own inverse. The most negative value is clamped
   * on the way in, so it maps to -1 like the signed format does.
   * \param [in] bits Bits per component
   * \param [in] toStorage Whether signed data goes in
   * \param [in,out] data Components
   * \param [in] count Component count
   */
  void flipSignBits(uint32_t bits, bool toStorage, void* data, size_t count);

  VertexFormatInfo lookupVertexFormat(const Functions& gl, VkFormat format);

  bool isFormatRenderable(const Functions& gl, VkFormat format);

  bool isFormatFilterable(const Functions& gl, VkFormat format);

  /**
   * \brief Format of one plane of a multi-plane format
   *
   * GL has no multi-plane textures, so each plane is a texture of its
   * own in the format views of that plane use.
   * \param [in] format Multi-plane format
   * \param [in] plane Plane index
   * \returns Plane format, or \c VK_FORMAT_UNDEFINED
   */
  VkFormat planeFormat(VkFormat format, uint32_t plane);

  /**
   * \brief Checks whether image units take the format
   */
  bool isFormatStorage(const Functions& gl, VkFormat format);

  /**
   * \brief Image unit format of a storage view
   *
   * GL_BGRA for buffer views in BGRA formats: those go through an RGBA8
   * unit, which sees the channels in memory order, so shaders swap them.
   */
  GLenum storageImageFormat(const Functions& gl, VkFormat format, bool buffer);

  /**
   * \brief Checks whether texture buffers take the format
   */
  bool isFormatTexelBuffer(const Functions& gl, VkFormat format);

  /**
   * \brief How shaders convert the texels of a buffer view
   *
   * Texture buffers have no signed normalized, packed or BGRA formats
   * (GL 4.6 table 8.16). Those views read the memory through a format
   * of the same size and the shader rebuilds the value.
   */
  enum class TexelConversion : int32_t {
    None      = 0,
    Snorm8    = 1,
    Snorm16   = 2,
    Bgra8     = 3,
    Rgb10a2   = 4,
    Rg11b10f  = 5,
    Rgb10a2ui = 6,
  };

  /**
   * \brief Internal format of texture buffers for a view format
   *
   * \param [in] info View format
   * \param [out] conversion What the shader does with the texels
   * \returns Internal format to create the texture buffer with
   */
  GLenum texelBufferFormat(const FormatInfo& info, TexelConversion& conversion);

}

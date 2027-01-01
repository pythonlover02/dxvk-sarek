#pragma once

#include <atomic>

#include "../dxvk/dxvk_format.h"
#include "../dxvk/dxvk_resource.h"
#include "../dxvk/dxvk_util.h"

#include "dxgl_include.h"
#include "dxgl_handle.h"

namespace dxvk {

  class DxvkDevice;
  class DxvkImageView;

  enum class DxvkSharedHandleMode {
      None,
      Import,
      Export,
  };


  struct DxvkSharedHandleInfo {
    DxvkSharedHandleMode mode = DxvkSharedHandleMode::None;
    VkExternalMemoryHandleTypeFlagBits type = VK_EXTERNAL_MEMORY_HANDLE_TYPE_FLAG_BITS_MAX_ENUM;
    union {
      HANDLE handle = INVALID_HANDLE_VALUE;
      const wchar_t* name;
    };
  };


  struct DxvkImageCreateInfo {
    VkImageType type;
    VkFormat format;
    VkImageCreateFlags flags;
    VkSampleCountFlagBits sampleCount;
    VkExtent3D extent;
    uint32_t numLayers;
    uint32_t mipLevels;
    VkImageUsageFlags usage;
    VkPipelineStageFlags stages;
    VkAccessFlags access;
    VkImageTiling tiling;
    VkImageLayout layout;
    VkImageLayout initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkBool32 shared = VK_FALSE;
    uint32_t        viewFormatCount = 0;
    const VkFormat* viewFormats     = nullptr;
    DxvkSharedHandleInfo sharing;
  };


  struct DxvkImageViewCreateInfo {
    VkImageViewType type = VK_IMAGE_VIEW_TYPE_2D;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageUsageFlags usage = 0;
    VkImageAspectFlags aspect = 0;
    uint32_t minLevel  = 0;
    uint32_t numLevels = 0;
    uint32_t minLayer  = 0;
    uint32_t numLayers = 0;
    VkComponentMapping swizzle = {
      VK_COMPONENT_SWIZZLE_IDENTITY,
      VK_COMPONENT_SWIZZLE_IDENTITY,
      VK_COMPONENT_SWIZZLE_IDENTITY,
      VK_COMPONENT_SWIZZLE_IDENTITY,
    };
  };


  /**
   * \brief GL texture storage
   */
  class GlTexture : public RcObject {

  public:

    GlTexture(DxvkDevice* device);

    ~GlTexture();

    void create(const DxvkImageCreateInfo& info);

    GLuint name() const { return m_name; }
    GLenum target() const { return m_target; }
    bool isRenderbuffer() const { return m_renderbuffer; }
    bool isImmutable() const { return m_immutable; }

    /// Block compressed 3D image stored as decoded texels
    bool isDecoded() const { return m_decoded; }

    /**
     * \brief Original blocks of a decoded image
     *
     * Kept so that copies and readbacks return the data that was
     * uploaded, not a new encoding of it. Tightly packed blocks of
     * every slice of the level.
     */
    std::vector<char>& decodedBlocks(uint32_t level);

    VkExtent3D decodedBlockCount(uint32_t level) const;
    GLenum internalFormat() const { return m_internalFormat; }

    struct ViewState {
      int32_t baseLevel = -1;
      int32_t maxLevel  = -1;
      GLint   swizzle[4] = { GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA };
      GLenum  srgbDecode = GL_DECODE_EXT;
      GLenum  depthMode  = GL_DEPTH_COMPONENT;
    } viewState;

  private:

    DxvkDevice* m_device;
    GLuint      m_name         = 0;
    GLenum      m_target       = 0;
    GLenum      m_internalFormat = 0;
    bool        m_renderbuffer = false;
    bool        m_immutable    = false;
    bool        m_decoded      = false;

    VkFormat    m_blockFormat  = VK_FORMAT_UNDEFINED;
    VkExtent3D  m_extent       = { };
    std::vector<std::vector<char>> m_blocks;

  };


  /**
   * \brief Image resource
   */
  class DxvkImage : public DxvkResource {
    friend class DxvkContext;
    friend class DxvkImageView;
  public:

    struct OwnedStorage { };

    DxvkImage(
            DxvkDevice*           device,
      const DxvkImageCreateInfo&  createInfo,
            VkMemoryPropertyFlags memFlags,
            OwnedStorage          tag);

    DxvkImage(
      const DxvkDevice*           device,
      const DxvkImageCreateInfo&  info,
            VkImage               image);

    ~DxvkImage();

    VkImage handle() const {
      return gl::toHandle<VkImage>(m_texture.ptr());
    }

    const DxvkImageCreateInfo& info() const {
      return m_info;
    }

    VkMemoryPropertyFlags memFlags() const {
      return m_memFlags;
    }

    void* mapPtr(VkDeviceSize offset) const {
      return nullptr;
    }

    const DxvkFormatInfo* formatInfo() const {
      return imageFormatInfo(m_info.format);
    }

    VkExtent3D mipLevelExtent(uint32_t level) const {
      return util::computeMipLevelExtent(m_info.extent, level);
    }

    VkExtent3D mipLevelExtent(uint32_t level, VkImageAspectFlags aspect) const {
      return util::computeMipLevelExtent(m_info.extent, level, m_info.format, aspect);
    }

    VkSubresourceLayout querySubresourceLayout(
      const VkImageSubresource& subresource) const {
      return VkSubresourceLayout();
    }

    VkImageLayout pickLayout(VkImageLayout layout) const {
      return m_info.layout == VK_IMAGE_LAYOUT_GENERAL
        ? VK_IMAGE_LAYOUT_GENERAL : layout;
    }

    void setLayout(VkImageLayout layout) {
      m_info.layout = layout;
    }

    bool isFullSubresource(
      const VkImageSubresourceLayers& subresource,
            VkExtent3D                extent) const {
      return subresource.aspectMask == this->formatInfo()->aspectMask
          && extent == this->mipLevelExtent(subresource.mipLevel);
    }

    bool isViewCompatible(VkFormat format) const {
      bool result = m_info.format == format;
      for (uint32_t i = 0; i < m_viewFormats.size() && !result; i++)
        result |= m_viewFormats[i] == format;
      return result;
    }

    VkDeviceSize memSize() const {
      return m_memSize;
    }

    VkImageSubresourceRange getAvailableSubresources() const {
      VkImageSubresourceRange result;
      result.aspectMask     = formatInfo()->aspectMask;
      result.baseMipLevel   = 0;
      result.levelCount     = info().mipLevels;
      result.baseArrayLayer = 0;
      result.layerCount     = info().numLayers;
      return result;
    }

    HANDLE sharedHandle() const {
      return INVALID_HANDLE_VALUE;
    }

    GlTexture* glTexture() {
      m_texture->create(m_info);
      return m_texture.ptr();
    }

    /**
     * \brief Whether the planes are images of their own
     */
    bool isMultiPlane() const {
      return m_planes.size() != 0;
    }

    /**
     * \brief Image holding a plane of a multi-plane image
     *
     * GL has no multi-plane textures, so each plane is an image
     * in the format of its views, at the size of the plane.
     * \param [in] aspect Plane aspect
     * \returns The plane image, or this image if it has no planes
     */
    DxvkImage* plane(VkImageAspectFlags aspect) {
      if (!isMultiPlane() || (aspect & (VK_IMAGE_ASPECT_COLOR_BIT | VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)))
        return this;

      return m_planes[vk::getPlaneIndex(aspect)].ptr();
    }

  private:

    DxvkDevice*           m_device;
    DxvkImageCreateInfo   m_info;
    VkMemoryPropertyFlags m_memFlags;
    Rc<GlTexture>         m_texture;
    VkDeviceSize          m_memSize = 0;

    small_vector<VkFormat, 4> m_viewFormats;
    small_vector<Rc<DxvkImage>, 2> m_planes;

  };


  /**
   * \brief Image view
   */
  class DxvkImageView : public DxvkResource {
    friend class DxvkImage;
  public:

    DxvkImageView(
      const Rc<vk::DeviceFn>&         vkd,
      const Rc<DxvkImage>&            image,
      const DxvkImageViewCreateInfo&  info);

    ~DxvkImageView();

    VkImageView handle() const {
      return gl::toHandle<VkImageView>(this);
    }

    VkImageView handle(VkImageViewType viewType) const {
      return handle();
    }

    VkImageViewType type() const {
      return m_info.type;
    }

    const DxvkImageViewCreateInfo& info() const {
      return m_info;
    }

    VkImage imageHandle() const {
      return m_image->handle();
    }

    const DxvkImageCreateInfo& imageInfo() const {
      return m_image->info();
    }

    const Rc<DxvkImage>& image() const {
      return m_image;
    }

    const DxvkFormatInfo* formatInfo() const {
      return imageFormatInfo(m_info.format);
    }

    uint64_t cookie() const {
      return m_cookie;
    }

    VkExtent3D mipLevelExtent(uint32_t level) const {
      return m_image->mipLevelExtent(level + m_info.minLevel, m_info.aspect);
    }

    VkImageSubresourceRange subresources() const {
      VkImageSubresourceRange result;
      result.aspectMask     = m_info.aspect;
      result.baseMipLevel   = m_info.minLevel;
      result.levelCount     = m_info.numLevels;
      result.baseArrayLayer = m_info.minLayer;
      result.layerCount     = m_info.numLayers;
      return result;
    }

    VkImageSubresourceRange imageSubresources() const {
      VkImageSubresourceRange result;
      result.aspectMask     = m_info.aspect;
      result.baseMipLevel   = m_info.minLevel;
      result.levelCount     = m_info.numLevels;
      if (likely(m_image->info().type != VK_IMAGE_TYPE_3D)) {
        result.baseArrayLayer = m_info.minLayer;
        result.layerCount     = m_info.numLayers;
      } else {
        result.baseArrayLayer = 0;
        result.layerCount     = 1;
      }
      return result;
    }

    VkImageLayout pickLayout(VkImageLayout layout) const {
      return m_image->pickLayout(layout);
    }

    bool matchesView(const Rc<DxvkImageView>& view) const {
      if (this == view.ptr())
        return true;

      return this->image()        == view->image()
          && this->subresources() == view->subresources()
          && this->info().type    == view->info().type
          && this->info().format  == view->info().format;
    }

    bool checkSubresourceOverlap(const Rc<DxvkImageView>& view) const {
      if (likely(m_image != view->m_image))
        return false;

      return vk::checkSubresourceRangeOverlap(
        this->imageSubresources(),
        view->imageSubresources());
    }

    /**
     * \brief Binds the view to the active texture unit
     *
     * \param [in] target Texture target the shader declares,
     *    zero for the one matching the view type
     * \returns Texture target, or 0 if it cannot be sampled
     */
    GLenum bindTexture(const gl::Functions& gl, GLenum target = 0);

    /**
     * \brief Texture object of the view
     *
     * Its own object with texture views, the image texture otherwise.
     * Creates it if needed, so only call this on the GL thread.
     */
    GLuint glName(const gl::Functions& gl, GLenum target = 0);

    /**
     * \brief Texture object for texture handles
     *
     * Only texture views qualify, a handle freezes the state of its
     * texture and the image texture changes with the view bound. Zero
     * if there is no texture view for the target.
     */
    GLuint glHandleName(const gl::Functions& gl, GLenum target);

    /**
     * \brief Texture object covering only the layers of the view
     *
     * For layered framebuffer attachments. Zero if it would
     * need a texture view that the driver cannot create.
     */
    GLuint glLayeredName(const gl::Functions& gl);

    /**
     * \brief Texture object with the format of the view
     *
     * A layer array view for attachments when the view format differs
     * from what the image texture stores, sRGB encoding included. Zero
     * when it does not or GL has no such view.
     */
    GLuint glFormatName(const gl::Functions& gl);

  private:

    bool hasOwnFormat(const gl::Functions& gl) const;

    DxvkDevice*             m_device;
    Rc<DxvkImage>           m_image;
    DxvkImageViewCreateInfo m_info;
    uint64_t                m_cookie;

    static constexpr uint32_t ViewTargetCount = 7;

    std::array<GLuint, ViewTargetCount> m_views = { };
    uint32_t                m_viewTried   = 0;

    GLuint createView(const gl::Functions& gl, GLenum target);

    bool viewLayers(const gl::Functions& gl, GLenum target, GLuint* minLayer, GLuint* numLayers) const;

    GLenum defaultTarget() const;

    static uint32_t viewTargetIndex(GLenum target);

    static std::atomic<uint64_t> s_cookie;

  };

}

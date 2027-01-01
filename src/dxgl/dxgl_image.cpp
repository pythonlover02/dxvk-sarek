#include "dxgl_bcdec.h"
#include "dxgl_device.h"
#include "dxgl_format.h"
#include "dxgl_image.h"
#include "dxgl_state.h"

namespace dxvk {

  std::atomic<uint64_t> DxvkImageView::s_cookie = { 0ull };


  GlTexture::GlTexture(DxvkDevice* device)
  : m_device(device) {

  }


  GlTexture::~GlTexture() {
    if (!m_name)
      return;

    GLuint name = m_name;
    bool renderbuffer = m_renderbuffer;

    m_device->runAsync([name, renderbuffer] (GlState& state) {
      // Texture handles have to go while the texture still exists
      state.forgetTexture(name);

      if (renderbuffer)
        state.gl.glDeleteRenderbuffers(1, &name);
      else
        ::glDeleteTextures(1, &name);
    });
  }


  VkExtent3D GlTexture::decodedBlockCount(uint32_t level) const {
    VkExtent3D extent = util::computeMipLevelExtent(m_extent, level);
    return util::computeBlockCount(extent, imageFormatInfo(m_blockFormat)->blockSize);
  }


  std::vector<char>& GlTexture::decodedBlocks(uint32_t level) {
    std::vector<char>& data = m_blocks.at(level);

    if (data.empty()) {
      VkExtent3D blocks = decodedBlockCount(level);
      data.resize(size_t(blocks.width) * blocks.height * blocks.depth
        * imageFormatInfo(m_blockFormat)->elementSize);
    }

    return data;
  }


  void GlTexture::create(const DxvkImageCreateInfo& info) {
    if (likely(m_name))
      return;

    const gl::Functions& gl = m_device->gl();

    gl::FormatInfo format = gl::lookupFormat(gl, info.format);

    // GL has no 3D textures in these block formats
    if (info.type == VK_IMAGE_TYPE_3D && gl::isDecodableFormat(info.format)) {
      format = gl::lookupFormat(gl, gl::decodedFormat(info.format));
      m_decoded = true;
      m_blockFormat = info.format;
      m_extent = info.extent;
      m_blocks.resize(info.mipLevels);
    }

    // Linear images with sRGB views are stored as sRGB and
    // linear views turn decoding off, needs EXT_texture_sRGB_decode.
    if (gl.features.textureSrgbDecode && !m_decoded) {
      for (uint32_t i = 0; i < info.viewFormatCount; i++) {
        gl::FormatInfo viewFormat = gl::lookupFormat(gl, info.viewFormats[i]);

        // GL_SR8_EXT and GL_SRG8_EXT cannot be rendered to, keep
        // render targets in the linear format there
        if ((info.usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)
         && !gl::isFormatRenderable(gl, info.viewFormats[i]))
          continue;

        if (viewFormat.linearFormat && viewFormat.linearFormat == format.internalFormat) {
          format.internalFormat = viewFormat.internalFormat;
          break;
        }
      }
    }

    if (!format.internalFormat) {
      Logger::err(str::format("GL: Unsupported image format ", info.format));
      format = gl::lookupFormat(gl, VK_FORMAT_R8G8B8A8_UNORM);
    }

    uint32_t width  = std::max(info.extent.width,  1u);
    uint32_t height = std::max(info.extent.height, 1u);
    uint32_t depth  = std::max(info.extent.depth,  1u);

    m_internalFormat = format.internalFormat;

    if (info.sampleCount > VK_SAMPLE_COUNT_1_BIT) {
      GLsizei samples = GLsizei(info.sampleCount);
      GLsizei layers = GLsizei(info.numLayers);

      if (gl.features.textureMultisample) {
        m_target = layers > 1 ? GL_TEXTURE_2D_MULTISAMPLE_ARRAY : GL_TEXTURE_2D_MULTISAMPLE;
        m_immutable = gl.features.textureStorageMultisample;

        ::glGenTextures(1, &m_name);
        ::glBindTexture(m_target, m_name);

        if (m_immutable && layers > 1)
          gl.glTexStorage3DMultisample(m_target, samples, format.internalFormat, width, height, layers, GL_TRUE);
        else if (m_immutable)
          gl.glTexStorage2DMultisample(m_target, samples, format.internalFormat, width, height, GL_TRUE);
        else if (layers > 1)
          gl.glTexImage3DMultisample(m_target, samples, format.internalFormat, width, height, layers, GL_TRUE);
        else
          gl.glTexImage2DMultisample(m_target, samples, format.internalFormat, width, height, GL_TRUE);
      } else {
        m_target = GL_RENDERBUFFER;
        m_renderbuffer = true;
        gl.glGenRenderbuffers(1, &m_name);
        gl.glBindRenderbuffer(GL_RENDERBUFFER, m_name);
        gl.glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, format.internalFormat, width, height);
      }
      return;
    }

    // With texture views, cube arrays are 2D arrays viewed as cubes.
    // Without them, sampling as a cube array wins over 2D array views.
    if (info.type == VK_IMAGE_TYPE_3D)
      m_target = GL_TEXTURE_3D;
    else if ((info.flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) && info.numLayers == 6)
      m_target = GL_TEXTURE_CUBE_MAP;
    else if ((info.flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) && !(info.numLayers % 6)
          && gl.features.cubeMapArray && !gl.features.textureView)
      m_target = GL_TEXTURE_CUBE_MAP_ARRAY;
    else if (info.numLayers > 1)
      m_target = GL_TEXTURE_2D_ARRAY;
    else
      m_target = GL_TEXTURE_2D;

    ::glGenTextures(1, &m_name);
    ::glBindTexture(m_target, m_name);

    // Null data must not read from a bound unpack buffer.
    gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

    const DxvkFormatInfo* formatInfo = imageFormatInfo(info.format);

    // Immutable storage lets views get their own texture objects
    m_immutable = gl.features.textureView;

    if (m_immutable) {
      GLsizei levels = GLsizei(info.mipLevels);

      switch (m_target) {
        case GL_TEXTURE_2D:
        case GL_TEXTURE_CUBE_MAP:
          gl.glTexStorage2D(m_target, levels, format.internalFormat, width, height);
          break;

        case GL_TEXTURE_2D_ARRAY:
        case GL_TEXTURE_CUBE_MAP_ARRAY:
          gl.glTexStorage3D(m_target, levels, format.internalFormat, width, height, GLsizei(info.numLayers));
          break;

        case GL_TEXTURE_3D:
          gl.glTexStorage3D(m_target, levels, format.internalFormat, width, height, depth);
          break;
      }
    }

    for (uint32_t level = 0; level < info.mipLevels && !m_immutable; level++) {
      uint32_t w = std::max(width  >> level, 1u);
      uint32_t h = std::max(height >> level, 1u);
      uint32_t d = std::max(depth  >> level, 1u);

      if (format.compressed) {
        VkExtent3D blocks = util::computeBlockCount(
          VkExtent3D { w, h, d }, formatInfo->blockSize);
        GLsizei size = GLsizei(blocks.width * blocks.height * formatInfo->elementSize);

        switch (m_target) {
          case GL_TEXTURE_2D:
            gl.glCompressedTexImage2D(m_target, level, format.internalFormat, w, h, 0, size, nullptr);
            break;

          case GL_TEXTURE_CUBE_MAP:
            for (uint32_t face = 0; face < 6; face++)
              gl.glCompressedTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, level, format.internalFormat, w, h, 0, size, nullptr);
            break;

          case GL_TEXTURE_2D_ARRAY:
          case GL_TEXTURE_CUBE_MAP_ARRAY:
            gl.glCompressedTexImage3D(m_target, level, format.internalFormat, w, h, info.numLayers, 0, size * info.numLayers, nullptr);
            break;

          case GL_TEXTURE_3D:
            gl.glCompressedTexImage3D(m_target, level, format.internalFormat, w, h, d, 0, size * d, nullptr);
            break;
        }
      } else {
        switch (m_target) {
          case GL_TEXTURE_2D:
            ::glTexImage2D(m_target, level, format.internalFormat, w, h, 0, format.format, format.type, nullptr);
            break;

          case GL_TEXTURE_CUBE_MAP:
            for (uint32_t face = 0; face < 6; face++)
              ::glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, level, format.internalFormat, w, h, 0, format.format, format.type, nullptr);
            break;

          case GL_TEXTURE_2D_ARRAY:
          case GL_TEXTURE_CUBE_MAP_ARRAY:
            gl.glTexImage3D(m_target, level, format.internalFormat, w, h, info.numLayers, 0, format.format, format.type, nullptr);
            break;

          case GL_TEXTURE_3D:
            gl.glTexImage3D(m_target, level, format.internalFormat, w, h, d, 0, format.format, format.type, nullptr);
            break;
        }
      }
    }

    ::glTexParameteri(m_target, GL_TEXTURE_BASE_LEVEL, 0);
    ::glTexParameteri(m_target, GL_TEXTURE_MAX_LEVEL, GLint(info.mipLevels - 1));
    viewState.baseLevel = 0;
    viewState.maxLevel  = int32_t(info.mipLevels - 1);

    // Otherwise single level textures stay incomplete until
    // a sampler is bound.
    ::glTexParameteri(m_target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    ::glTexParameteri(m_target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  }


  DxvkImage::DxvkImage(
          DxvkDevice*           device,
    const DxvkImageCreateInfo&  createInfo,
          VkMemoryPropertyFlags memFlags,
          OwnedStorage          tag)
  : m_device(device), m_info(createInfo), m_memFlags(memFlags),
    m_texture(new GlTexture(device)) {
    m_viewFormats.resize(createInfo.viewFormatCount);

    for (uint32_t i = 0; i < createInfo.viewFormatCount; i++)
      m_viewFormats[i] = createInfo.viewFormats[i];

    m_info.viewFormats = m_viewFormats.data();

    const DxvkFormatInfo* formatInfo = imageFormatInfo(createInfo.format);

    // Each plane is an image in the format of its views, the
    // planes count their own memory
    if (formatInfo->flags.test(DxvkFormatFlag::MultiPlane)) {
      uint32_t planeCount = vk::getPlaneCount(formatInfo->aspectMask);

      for (uint32_t i = 0; i < planeCount; i++) {
        VkImageAspectFlags aspect = vk::getPlaneAspect(i);

        DxvkImageCreateInfo planeInfo = createInfo;
        planeInfo.format = gl::planeFormat(createInfo.format, i);
        planeInfo.extent = util::computeMipLevelExtent(createInfo.extent, 0, createInfo.format, aspect);
        planeInfo.flags &= ~(VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT);
        planeInfo.viewFormatCount = 0;
        planeInfo.viewFormats = nullptr;

        // Other view formats of the plane have the same size
        small_vector<VkFormat, 4> planeViewFormats;

        for (uint32_t j = 0; j < createInfo.viewFormatCount; j++) {
          if (imageFormatInfo(createInfo.viewFormats[j])->elementSize == formatInfo->planes[i].elementSize)
            planeViewFormats.push_back(createInfo.viewFormats[j]);
        }

        if (planeViewFormats.size() > 1) {
          planeInfo.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
          planeInfo.viewFormatCount = planeViewFormats.size();
          planeInfo.viewFormats = planeViewFormats.data();
        }

        m_planes.push_back(new DxvkImage(device, planeInfo, memFlags, tag));
      }

      return;
    }

    for (uint32_t i = 0; i < createInfo.mipLevels; i++) {
      VkExtent3D blocks = util::computeBlockCount(mipLevelExtent(i), formatInfo->blockSize);
      m_memSize += blocks.width * blocks.height * blocks.depth
        * formatInfo->elementSize * createInfo.numLayers * uint32_t(createInfo.sampleCount);
    }

    m_device->notifyMemory(m_memSize, 0);
    m_device->notifyMemoryUse(m_memSize, 0);
  }


  DxvkImage::DxvkImage(
    const DxvkDevice*           device,
    const DxvkImageCreateInfo&  info,
          VkImage               image)
  : m_device(const_cast<DxvkDevice*>(device)), m_info(info), m_memFlags(0),
    m_texture(gl::fromHandle<GlTexture>(image)) {
    m_info.viewFormatCount = 0;
    m_info.viewFormats = nullptr;
  }


  DxvkImage::~DxvkImage() {
    m_device->notifyMemory(0, m_memSize);
    m_device->notifyMemoryUse(0, m_memSize);
  }


  DxvkImageView::DxvkImageView(
    const Rc<vk::DeviceFn>&         vkd,
    const Rc<DxvkImage>&            image,
    const DxvkImageViewCreateInfo&  info)
  : m_device(image->m_device), m_image(image), m_info(info),
    m_cookie(++s_cookie) {
    // Views of a plane are views of the image holding it
    if (m_image->isMultiPlane()) {
      m_image = m_image->plane(m_info.aspect);
      m_info.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    }
  }


  DxvkImageView::~DxvkImageView() {
    std::array<GLuint, ViewTargetCount> names = { };
    bool any = false;

    for (uint32_t i = 0; i < ViewTargetCount; i++) {
      names[i] = m_views[i];
      any |= names[i] != 0;
    }

    if (!any)
      return;

    m_device->runAsync([names] (GlState& state) {
      for (GLuint name : names) {
        if (name) {
          state.forgetTexture(name);
          ::glDeleteTextures(1, &name);
        }
      }
    });
  }


  static const GLenum s_viewTargets[] = {
    GL_TEXTURE_2D,
    GL_TEXTURE_2D_ARRAY,
    GL_TEXTURE_CUBE_MAP,
    GL_TEXTURE_CUBE_MAP_ARRAY,
    GL_TEXTURE_3D,
    GL_TEXTURE_2D_MULTISAMPLE,
    GL_TEXTURE_2D_MULTISAMPLE_ARRAY,
  };


  uint32_t DxvkImageView::viewTargetIndex(GLenum target) {
    for (uint32_t i = 0; i < ViewTargetCount; i++) {
      if (s_viewTargets[i] == target)
        return i;
    }

    return ViewTargetCount;
  }


  GLenum DxvkImageView::defaultTarget() const {
    bool ms = m_image->info().sampleCount > VK_SAMPLE_COUNT_1_BIT;

    switch (m_info.type) {
      case VK_IMAGE_VIEW_TYPE_1D:
      case VK_IMAGE_VIEW_TYPE_2D:         return ms ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
      case VK_IMAGE_VIEW_TYPE_1D_ARRAY:
      case VK_IMAGE_VIEW_TYPE_2D_ARRAY:   return ms ? GL_TEXTURE_2D_MULTISAMPLE_ARRAY : GL_TEXTURE_2D_ARRAY;
      case VK_IMAGE_VIEW_TYPE_CUBE:       return GL_TEXTURE_CUBE_MAP;
      case VK_IMAGE_VIEW_TYPE_CUBE_ARRAY: return GL_TEXTURE_CUBE_MAP_ARRAY;
      case VK_IMAGE_VIEW_TYPE_3D:         return GL_TEXTURE_3D;
      default:                            return 0;
    }
  }


  bool DxvkImageView::viewLayers(const gl::Functions& gl, GLenum target, GLuint* minLayer, GLuint* numLayers) const {
    GLenum baseTarget = m_image->glTexture()->target();
    bool cubeCompatible = m_image->info().flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    uint32_t cubeCount = m_info.numLayers / 6;

    bool flatType = m_info.type == VK_IMAGE_VIEW_TYPE_1D || m_info.type == VK_IMAGE_VIEW_TYPE_1D_ARRAY
                 || m_info.type == VK_IMAGE_VIEW_TYPE_2D || m_info.type == VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    bool layerType = flatType || m_info.type == VK_IMAGE_VIEW_TYPE_CUBE || m_info.type == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;

    *minLayer = m_info.minLayer;
    *numLayers = m_info.numLayers;

    // Same set of dimensions the Vulkan DxvkImageView creates handles
    // for, so shaders see the same views on both backends. Which GL
    // targets a view may have comes from GL 4.6 table 8.21.
    switch (target) {
      case GL_TEXTURE_2D:
      case GL_TEXTURE_2D_MULTISAMPLE:
        *numLayers = 1;
        return flatType && baseTarget != GL_TEXTURE_3D;

      case GL_TEXTURE_2D_ARRAY:
      case GL_TEXTURE_2D_MULTISAMPLE_ARRAY:
        return layerType && baseTarget != GL_TEXTURE_3D;

      case GL_TEXTURE_CUBE_MAP:
        *numLayers = 6;
        return layerType && cubeCompatible && cubeCount
            && baseTarget != GL_TEXTURE_2D && baseTarget != GL_TEXTURE_3D;

      case GL_TEXTURE_CUBE_MAP_ARRAY:
        *numLayers = 6 * cubeCount;
        return layerType && cubeCompatible && cubeCount && gl.features.cubeMapArray
            && baseTarget != GL_TEXTURE_2D && baseTarget != GL_TEXTURE_3D;

      case GL_TEXTURE_3D:
        // Render target views see the slices of a 3D image as layers. A 3D
        // view has every slice of its level, framebuffers pick the slices.
        *minLayer = 0;
        *numLayers = 1;
        return (m_info.type == VK_IMAGE_VIEW_TYPE_3D || m_info.type == VK_IMAGE_VIEW_TYPE_2D_ARRAY)
            && baseTarget == GL_TEXTURE_3D;

      default:
        return false;
    }
  }


  GLuint DxvkImageView::createView(const gl::Functions& gl, GLenum target) {
    uint32_t index = viewTargetIndex(target);

    if (index >= ViewTargetCount)
      return 0;

    if (m_viewTried & (1u << index))
      return m_views[index];


    m_viewTried |= 1u << index;

    GlTexture* texture = m_image->glTexture();

    if (!texture->isImmutable() || texture->isRenderbuffer())
      return 0;

    GLuint minLayer = 0;
    GLuint numLayers = 0;

    if (!viewLayers(gl, target, &minLayer, &numLayers))
      return 0;

    GLenum format = gl::lookupFormat(gl, texture->isDecoded() && gl::isDecodableFormat(m_info.format)
      ? gl::decodedFormat(m_info.format) : m_info.format).internalFormat;
    GLenum baseFormat = texture->internalFormat();

    if (!format)
      return 0;

    // A view may only change the format within its compatibility
    // class (GL 4.6 table 8.22), depth formats have none
    if (format != baseFormat) {
      GLint viewClass = GL_NONE;
      GLint baseClass = GL_NONE;

      gl.glGetInternalformativ(GL_TEXTURE_2D, format, GL_VIEW_COMPATIBILITY_CLASS, 1, &viewClass);
      gl.glGetInternalformativ(GL_TEXTURE_2D, baseFormat, GL_VIEW_COMPATIBILITY_CLASS, 1, &baseClass);

      if (viewClass == GL_NONE || viewClass != baseClass) {
        Logger::warn(str::format("GL: Cannot view format ", m_image->info().format, " as ", m_info.format,
          ", sampling the image directly"));
        return 0;
      }
    }

    GLuint name = 0;
    ::glGenTextures(1, &name);
    gl.glTextureView(name, target, texture->name(), format,
      m_info.minLevel, m_info.numLevels, minLayer, numLayers);

    ::glBindTexture(target, name);
    m_views[index] = name;

    if (target == GL_TEXTURE_2D_MULTISAMPLE || target == GL_TEXTURE_2D_MULTISAMPLE_ARRAY)
      return name;

    // Fetches without a sampler object use these
    ::glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    ::glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    if (gl.features.textureSwizzle) {
      gl::FormatInfo viewFormat = gl::lookupFormat(gl, m_info.format);
      const GLint swizzle[4] = {
        gl::mapSwizzle(viewFormat, m_info.swizzle.r, 0), gl::mapSwizzle(viewFormat, m_info.swizzle.g, 1),
        gl::mapSwizzle(viewFormat, m_info.swizzle.b, 2), gl::mapSwizzle(viewFormat, m_info.swizzle.a, 3) };
      ::glTexParameteriv(target, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
    }

    if (gl.features.stencilTexturing && m_info.aspect == VK_IMAGE_ASPECT_STENCIL_BIT)
      ::glTexParameteri(target, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_STENCIL_INDEX);

    return name;
  }


  GLuint DxvkImageView::glName(const gl::Functions& gl, GLenum target) {
    GlTexture* texture = m_image->glTexture();

    if (!target)
      target = defaultTarget();

    if (texture->isImmutable() && !texture->isRenderbuffer()) {
      if (GLuint name = createView(gl, target))
        return name;
    }

    return texture->name();
  }


  GLuint DxvkImageView::glHandleName(const gl::Functions& gl, GLenum target) {
    return createView(gl, target ? target : defaultTarget());
  }


  GLuint DxvkImageView::glLayeredName(const gl::Functions& gl) {
    GlTexture* texture = m_image->glTexture();

    // A layered attachment covers every layer of its texture
    uint32_t layers = texture->target() == GL_TEXTURE_3D
      ? std::max(m_image->info().extent.depth >> m_info.minLevel, 1u)
      : m_image->info().numLayers;

    if (m_info.minLayer == 0 && m_info.numLayers >= layers && !hasOwnFormat(gl))
      return texture->name();

    if (texture->target() == GL_TEXTURE_3D)
      return m_info.minLayer == 0 && m_info.numLayers >= layers ? createView(gl, GL_TEXTURE_3D) : 0;

    bool ms = m_image->info().sampleCount > VK_SAMPLE_COUNT_1_BIT;
    return createView(gl, ms ? GL_TEXTURE_2D_MULTISAMPLE_ARRAY : GL_TEXTURE_2D_ARRAY);
  }


  bool DxvkImageView::hasOwnFormat(const gl::Functions& gl) const {
    GlTexture* texture = m_image->glTexture();

    if (texture->isDecoded())
      return false;

    // Compare with what the texture stores, which may be the sRGB
    // variant of the image format. GL_FRAMEBUFFER_SRGB only encodes
    // writes to sRGB attachments, so a linear view needs its own one.
    GLenum format = gl::lookupFormat(gl, m_info.format).internalFormat;
    return format && format != texture->internalFormat();
  }


  GLuint DxvkImageView::glFormatName(const gl::Functions& gl) {
    GlTexture* texture = m_image->glTexture();

    if (!texture->isImmutable() || texture->isRenderbuffer() || !hasOwnFormat(gl))
      return 0;

    if (texture->target() == GL_TEXTURE_3D)
      return createView(gl, GL_TEXTURE_3D);

    bool ms = m_image->info().sampleCount > VK_SAMPLE_COUNT_1_BIT;
    return createView(gl, ms ? GL_TEXTURE_2D_MULTISAMPLE_ARRAY : GL_TEXTURE_2D_ARRAY);
  }


  GLenum DxvkImageView::bindTexture(const gl::Functions& gl, GLenum requested) {
    GlTexture* texture = m_image->glTexture();
    GLenum target = texture->target();

    if (unlikely(texture->isRenderbuffer()))
      return 0;

    if (!requested)
      requested = defaultTarget();

    if (texture->isImmutable()) {
      // Shader dimensions the view type does not serve read nothing,
      // like null descriptors on Vulkan
      GLuint name = createView(gl, requested);

      if (name) {
        ::glBindTexture(requested, name);
        return requested;
      }

      GLuint minLayer, numLayers;

      if (!viewLayers(gl, requested, &minLayer, &numLayers) || requested != target)
        return 0;

      // No view for this format, fall back to the image texture
    }

    // Without views, the view state lives in the image texture,
    // which is fine as long as no draw binds two different views
    // of one image.
    ::glBindTexture(target, texture->name());

    if (target == GL_TEXTURE_2D_MULTISAMPLE || target == GL_TEXTURE_2D_MULTISAMPLE_ARRAY)
      return target;

    auto& state = texture->viewState;

    int32_t baseLevel = int32_t(m_info.minLevel);
    int32_t maxLevel  = int32_t(m_info.minLevel + m_info.numLevels - 1);

    if (state.baseLevel != baseLevel) {
      ::glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, baseLevel);
      state.baseLevel = baseLevel;
    }

    if (state.maxLevel != maxLevel) {
      ::glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, maxLevel);
      state.maxLevel = maxLevel;
    }

    if (gl.features.textureSwizzle) {
      gl::FormatInfo viewFormat = gl::lookupFormat(gl, m_info.format);
      const GLint swizzle[4] = {
        gl::mapSwizzle(viewFormat, m_info.swizzle.r, 0), gl::mapSwizzle(viewFormat, m_info.swizzle.g, 1),
        gl::mapSwizzle(viewFormat, m_info.swizzle.b, 2), gl::mapSwizzle(viewFormat, m_info.swizzle.a, 3) };

      if (std::memcmp(swizzle, state.swizzle, sizeof(swizzle))) {
        ::glTexParameteriv(target, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
        std::memcpy(state.swizzle, swizzle, sizeof(swizzle));
      }
    }

    if (gl.features.textureSrgbDecode) {
      // Only sRGB storage has anything to skip, see GlState::applyResources
      gl::FormatInfo format = gl::lookupFormat(gl, m_info.format);
      GLenum decode = format.linearFormat || format.internalFormat == texture->internalFormat()
        ? GL_DECODE_EXT : GL_SKIP_DECODE_EXT;

      if (state.srgbDecode != decode) {
        ::glTexParameteri(target, GL_TEXTURE_SRGB_DECODE_EXT, decode);
        state.srgbDecode = decode;
      }
    }

    if (gl.features.stencilTexturing && gl::lookupFormat(gl, m_info.format).depthStencil) {
      GLenum mode = m_info.aspect == VK_IMAGE_ASPECT_STENCIL_BIT ? GL_STENCIL_INDEX : GL_DEPTH_COMPONENT;

      if (state.depthMode != mode) {
        ::glTexParameteri(target, GL_DEPTH_STENCIL_TEXTURE_MODE, mode);
        state.depthMode = mode;
      }
    }

    return target;
  }

}

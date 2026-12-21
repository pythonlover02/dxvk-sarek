#include <cstring>

#include "dxgl_buffer.h"
#include "dxgl_device.h"
#include "dxgl_state.h"

namespace dxvk {

  GlBufferStorage::GlBufferStorage(
          DxvkDevice*           device,
          Mode                  mode,
          VkDeviceSize          size,
          GLenum                target,
          VkDeviceSize          alignment)
  : m_device(device), m_mode(mode),
    m_size(std::max<VkDeviceSize>(size, 4)), m_target(target) {
    switch (m_mode) {
      case Mode::Persistent:
      case Mode::Cached:
        if (alignment && m_device->bufferAllocator(m_mode == Mode::Cached).alloc(m_size, alignment, m_allocation)) {
          m_name = m_allocation.chunk->name;
          m_mapPtr = m_allocation.chunk->mapPtr;
          m_created = true;

          // Memory of earlier buffers, D3D initializes what it needs
          // but GL buffers start out zeroed like the rest of ours
          std::memset(mapPtr(base()), 0, size_t(m_size));
          m_device->notifyMemoryUse(m_size, 0);
          return;
        }

        // The frontend writes through the pointer right away.
        if (m_device->isGlThread()) {
          create();
        } else {
          m_device->runSync([this] (GlState&) {
            create();
          });
        }
        break;

      case Mode::Shadowed:
      case Mode::SystemMemory:
        m_mapPtr = _aligned_malloc(size_t(m_size), 256);
        std::memset(m_mapPtr, 0, size_t(m_size));
        break;

      case Mode::DeviceLocal:
        break;
    }

    m_device->notifyMemory(m_size, 0);
    m_device->notifyMemoryUse(m_size, 0);
  }


  GlBufferStorage::~GlBufferStorage() {
    m_device->notifyMemoryUse(0, m_size);

    if (m_allocation.chunk) {
      m_device->bufferAllocator(m_mode == Mode::Cached).free(m_allocation);
      return;
    }

    m_device->notifyMemory(0, m_size);

    if (m_mode == Mode::Shadowed || m_mode == Mode::SystemMemory)
      _aligned_free(m_mapPtr);

    if (m_name) {
      GLuint name = m_name;

      m_device->runAsync([name] (GlState& state) {
        state.gl.glDeleteBuffers(1, &name);
        state.forgetBuffer(name);
      });
    }
  }


  GLuint GlBufferStorage::glName() {
    if (unlikely(!m_created))
      create();

    return m_name;
  }


  void GlBufferStorage::prepareRead(VkDeviceSize offset, VkDeviceSize length) {
    if (m_mode != Mode::Shadowed || !length)
      return;

    const gl::Functions& gl = m_device->gl();

    GLuint name = glName();
    GLenum target = transferTarget(gl);
    length = std::min(length, m_size - offset);

    gl.glBindBuffer(target, name);
    gl.glBufferSubData(target, GLintptr(offset), GLsizeiptr(length),
      reinterpret_cast<const char*>(m_mapPtr) + offset);
  }


  void GlBufferStorage::finishWrite(VkDeviceSize offset, VkDeviceSize length) {
    if (m_mode != Mode::Shadowed || !length)
      return;

    const gl::Functions& gl = m_device->gl();

    GLenum target = transferTarget(gl);
    length = std::min(length, m_size - offset);

    gl.glBindBuffer(target, glName());
    gl.glGetBufferSubData(target, GLintptr(offset), GLsizeiptr(length),
      reinterpret_cast<char*>(m_mapPtr) + offset);
  }


  GLenum GlBufferStorage::transferTarget(const gl::Functions& gl) {
    // Keep uploads off the binding points the state tracker caches
    return gl.glCopyBufferSubData ? GL_COPY_WRITE_BUFFER : GL_ARRAY_BUFFER;
  }


  void GlBufferStorage::create() {
    m_created = true;

    if (m_mode == Mode::SystemMemory)
      return;

    const gl::Functions& gl = m_device->gl();

    gl.glGenBuffers(1, &m_name);
    gl.glBindBuffer(GL_ARRAY_BUFFER, m_name);

    if (m_mode == Mode::Persistent || m_mode == Mode::Cached) {
      GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_READ_BIT
                       | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;

      GLbitfield storageFlags = flags | GL_DYNAMIC_STORAGE_BIT;

      if (m_mode == Mode::Cached)
        storageFlags |= GL_CLIENT_STORAGE_BIT;

      gl.glBufferStorage(GL_ARRAY_BUFFER, GLsizeiptr(m_size), nullptr, storageFlags);

      m_mapPtr = gl.glMapBufferRange(GL_ARRAY_BUFFER, 0, GLsizeiptr(m_size), flags);

      if (!m_mapPtr)
        throw DxvkError("GL: Failed to map persistent buffer");

      std::memset(m_mapPtr, 0, size_t(m_size));
    } else {
      GLenum usage = m_mode == Mode::Shadowed
        ? GL_STREAM_DRAW
        : GL_STATIC_DRAW;

      gl.glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(m_size), m_mapPtr, usage);
    }
  }


  DxvkBuffer::DxvkBuffer(
          DxvkDevice*           device,
    const DxvkBufferCreateInfo& createInfo,
          VkMemoryPropertyFlags memFlags)
  : m_device    (device),
    m_info      (createInfo),
    m_memFlags  (memFlags) {
    m_mode   = pickMode();
    m_target = pickTarget();

    // Align slices so that we do not violate any alignment
    // requirements imposed by the GL implementation
    VkDeviceSize sliceAlignment = computeSliceAlignment();
    m_physSliceLength = createInfo.size;
    m_physSliceStride = align(createInfo.size, sliceAlignment);
    m_physSliceCount  = std::max<VkDeviceSize>(1, 256 / m_physSliceStride);

    // Limit size of multi-slice buffers to reduce fragmentation
    constexpr VkDeviceSize MaxBufferSize = 256 << 10;

    m_physSliceMaxCount = MaxBufferSize >= m_physSliceStride
      ? MaxBufferSize / m_physSliceStride
      : 1;

    // Buffer textures cannot start at an offset before GL 4.3,
    // so every slice needs a buffer of its own.
    constexpr VkBufferUsageFlags texelUsage =
      VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT |
      VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT;

    // Those also cannot share a GL buffer with others
    if ((createInfo.usage & texelUsage) && !device->gl().features.textureBufferRange) {
      m_physSliceCount    = 1;
      m_physSliceMaxCount = 1;
    } else {
      m_sliceAlignment    = sliceAlignment;
    }

    m_buffer = allocBuffer(m_physSliceCount);

    DxvkBufferSliceHandle slice;
    slice.handle = gl::toHandle<VkBuffer>(m_buffer.storage.ptr());
    slice.offset = m_buffer.storage->base();
    slice.length = m_physSliceLength;
    slice.mapPtr = m_buffer.storage->mapPtr(slice.offset);

    m_physSlice = slice;
    m_lazyAlloc = m_physSliceCount > 1;
  }


  DxvkBuffer::~DxvkBuffer() {

  }


  DxvkBufferHandle DxvkBuffer::allocBuffer(VkDeviceSize sliceCount) const {
    DxvkBufferHandle handle;
    handle.storage = new GlBufferStorage(m_device, m_mode,
      m_physSliceStride * sliceCount, m_target, m_sliceAlignment);
    return handle;
  }


  VkDeviceSize DxvkBuffer::computeSliceAlignment() const {
    const gl::Functions& gl = m_device->gl();

    VkDeviceSize result = sizeof(uint32_t);

    if (m_info.usage & VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)
      result = std::max(result, VkDeviceSize(gl.uboAlignment));

    if (m_info.usage & (VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
                      | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT
                      | VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT))
      result = std::max({ result, VkDeviceSize(256), VkDeviceSize(gl.tboAlignment), VkDeviceSize(gl.ssboAlignment) });

    if (m_info.usage & (VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT))
      result = std::max(result, VkDeviceSize(256));

    if (m_memFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
      result = std::max(result, VkDeviceSize(64));

    return result;
  }


  GlBufferStorage::Mode DxvkBuffer::pickMode() const {
    constexpr VkBufferUsageFlags gpuUsage =
      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
      VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
      VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
      VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT |
      VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT |
      VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
      VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT;

    bool hostVisible = m_memFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;

    if (!(m_info.usage & gpuUsage)) {
      if (!hostVisible)
        return GlBufferStorage::Mode::DeviceLocal;

      // Copies into client memory stall, so readback buffers are GL
      // buffers and only mapping them waits, as on Vulkan
      const gl::Functions& gl = m_device->gl();

      if ((m_info.usage & VK_BUFFER_USAGE_TRANSFER_DST_BIT)
       && (m_memFlags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)
       && gl.features.bufferStorage)
        return GlBufferStorage::Mode::Cached;

      // Upload buffers only feed copies, those can use client memory
      return GlBufferStorage::Mode::SystemMemory;
    }

    if (!hostVisible)
      return GlBufferStorage::Mode::DeviceLocal;

    const gl::Functions& gl = m_device->gl();

    // Legacy programs read constants from the CPU copy through uniform
    // arrays, reading them back from a GPU mapping would be slow
    if (gl.mode == gl::Mode::Legacy && !(m_info.usage & gpuUsage & ~VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT))
      return GlBufferStorage::Mode::Shadowed;

    return gl.features.bufferStorage
      ? GlBufferStorage::Mode::Persistent
      : GlBufferStorage::Mode::Shadowed;
  }


  GLenum DxvkBuffer::pickTarget() const {
    if (m_info.usage & VK_BUFFER_USAGE_INDEX_BUFFER_BIT)
      return GL_ELEMENT_ARRAY_BUFFER;

    if (m_info.usage & VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)
      return GL_UNIFORM_BUFFER;

    return GL_ARRAY_BUFFER;
  }


  DxvkBufferView::DxvkBufferView(
          DxvkDevice*               device,
    const Rc<DxvkBuffer>&           buffer,
    const DxvkBufferViewCreateInfo& info)
  : m_device(device), m_buffer(buffer), m_info(info) {

  }


  DxvkBufferView::~DxvkBufferView() {
    if (m_texture) {
      GLuint texture = m_texture;

      m_device->runAsync([texture] (GlState& state) {
        ::glDeleteTextures(1, &texture);
      });
    }
  }


  VkDeviceSize DxvkBufferView::textureBase(const gl::Functions& gl, const DxvkBufferSliceHandle& slice) const {
    // GL buffer textures start at an offset aligned to
    // TEXTURE_BUFFER_OFFSET_ALIGNMENT, or at zero without
    // texture_buffer_range. The shader adds the remaining
    // element offset and checks the view bounds itself.
    return gl.features.textureBufferRange
      ? slice.offset - slice.offset % VkDeviceSize(gl.tboAlignment)
      : 0;
  }


  std::pair<int32_t, int32_t> DxvkBufferView::glRange(const gl::Functions& gl, const DxvkBufferSliceHandle& slice) const {
    VkDeviceSize elementSize = imageFormatInfo(m_info.format)->elementSize;
    VkDeviceSize base = textureBase(gl, slice);

    return { int32_t((slice.offset - base) / elementSize), int32_t(slice.length / elementSize) };
  }


  GLuint DxvkBufferView::glTexture(const DxvkBufferSliceHandle& slice) {
    const gl::Functions& gl = m_device->gl();

    if (!gl.glTexBuffer)
      return 0;

    if (!m_texture)
      ::glGenTextures(1, &m_texture);

    if (!m_slice.eq(slice)) {
      m_slice = slice;

      gl::TexelConversion conversion;
      GLenum internalFormat = gl::texelBufferFormat(gl::lookupFormat(gl, m_info.format), conversion);
      GLuint buffer = slice.storage()->glName();
      VkDeviceSize elementSize = imageFormatInfo(m_info.format)->elementSize;

      ::glBindTexture(GL_TEXTURE_BUFFER, m_texture);

      VkDeviceSize base = textureBase(gl, slice);

      if (gl.features.textureBufferRange) {
        gl.glTexBufferRange(GL_TEXTURE_BUFFER, internalFormat, buffer,
          GLintptr(base), GLsizeiptr(slice.offset + slice.length - base));
      } else {
        gl.glTexBuffer(GL_TEXTURE_BUFFER, internalFormat, buffer);
      }

      // D3D views start at a whole element, so this only
      // fires on a frontend bug
      if ((slice.offset - base) % elementSize)
        Logger::err(str::format("GL: Buffer view offset ", slice.offset, " not a multiple of element size ", elementSize));
    }

    return m_texture;
  }

}

#pragma once

#include <vector>

#include "../dxvk/dxvk_format.h"
#include "../dxvk/dxvk_hash.h"
#include "../dxvk/dxvk_resource.h"

#include "dxgl_include.h"
#include "dxgl_handle.h"
#include "dxgl_memory.h"

namespace dxvk {

  class DxvkDevice;

  struct DxvkBufferCreateInfo {
    VkDeviceSize size;
    VkBufferUsageFlags usage;
    VkPipelineStageFlags stages;
    VkAccessFlags access;
  };


  struct DxvkBufferViewCreateInfo {
    VkFormat format;
    VkDeviceSize rangeOffset;
    VkDeviceSize rangeLength;
  };


  /**
   * \brief GL buffer storage
   */
  class GlBufferStorage : public RcObject {

  public:

    enum class Mode : uint32_t {
      Persistent,
      /// Persistent, in memory that the CPU reads quickly
      Cached,
      Shadowed,
      DeviceLocal,
      SystemMemory,
    };

    /**
     * \brief Creates buffer storage
     *
     * \param [in] device Device
     * \param [in] mode Where the data lives
     * \param [in] size Size in bytes
     * \param [in] target Binding point the buffer is made for
     * \param [in] alignment Persistent and cached storage with a non zero alignment
     *    takes a range of a shared GL buffer, see GlBufferAllocator
     */
    GlBufferStorage(
            DxvkDevice*           device,
            Mode                  mode,
            VkDeviceSize          size,
            GLenum                target,
            VkDeviceSize          alignment = 0);

    ~GlBufferStorage();

    Mode mode() const {
      return m_mode;
    }

    VkDeviceSize size() const {
      return m_size;
    }

    /**
     * \brief Offset of the storage in its GL buffer
     *
     * Offsets passed to the storage and those of slices count from
     * the start of the GL buffer.
     */
    VkDeviceSize base() const {
      return m_allocation.offset;
    }

    VkDeviceSize end() const {
      return m_allocation.offset + m_size;
    }

    void* mapPtr(VkDeviceSize offset) const {
      return m_mapPtr ? reinterpret_cast<char*>(m_mapPtr) + offset : nullptr;
    }

    GLuint glName();

    static GLenum transferTarget(const gl::Functions& gl);

    void prepareRead(VkDeviceSize offset, VkDeviceSize length);

    void finishWrite(VkDeviceSize offset, VkDeviceSize length);

  private:

    DxvkDevice*   m_device;
    Mode          m_mode;
    VkDeviceSize  m_size;
    GLenum        m_target;
    GLuint        m_name    = 0;
    void*         m_mapPtr  = nullptr;
    bool          m_created = false;

    GlBufferAllocation m_allocation;

    void create();

  };


  struct DxvkBufferHandle {
    Rc<GlBufferStorage> storage;
  };


  struct DxvkBufferSliceHandle {
    VkBuffer      handle;
    VkDeviceSize  offset;
    VkDeviceSize  length;
    void*         mapPtr;

    bool eq(const DxvkBufferSliceHandle& other) const {
      return handle == other.handle
          && offset == other.offset
          && length == other.length;
    }

    size_t hash() const {
      DxvkHashState result;
      result.add(std::hash<VkBuffer>()(handle));
      result.add(std::hash<VkDeviceSize>()(offset));
      result.add(std::hash<VkDeviceSize>()(length));
      return result;
    }

    GlBufferStorage* storage() const {
      return gl::fromHandle<GlBufferStorage>(handle);
    }
  };


  /**
   * \brief Buffer resource
   */
  class DxvkBuffer : public DxvkResource {
    friend class DxvkBufferView;
  public:

    DxvkBuffer(
            DxvkDevice*           device,
      const DxvkBufferCreateInfo& createInfo,
            VkMemoryPropertyFlags memFlags);

    ~DxvkBuffer();

    const DxvkBufferCreateInfo& info() const {
      return m_info;
    }

    VkMemoryPropertyFlags memFlags() const {
      return m_memFlags;
    }

    void* mapPtr(VkDeviceSize offset) const {
      return reinterpret_cast<char*>(m_physSlice.mapPtr) + offset;
    }

    DxvkBufferSliceHandle getSliceHandle() const {
      return m_physSlice;
    }

    DxvkBufferSliceHandle getSliceHandle(VkDeviceSize offset, VkDeviceSize length) const {
      DxvkBufferSliceHandle result;
      result.handle = m_physSlice.handle;
      result.offset = m_physSlice.offset + offset;
      result.length = length;
      result.mapPtr = m_physSlice.mapPtr ? mapPtr(offset) : nullptr;
      return result;
    }

    VkDeviceSize getDynamicOffset(VkDeviceSize offset) const {
      return m_physSlice.offset + offset;
    }

    DxvkBufferSliceHandle rename(const DxvkBufferSliceHandle& slice) {
      return std::exchange(m_physSlice, slice);
    }

    uint32_t getXfbVertexStride() const {
      return m_vertexStride;
    }

    void setXfbVertexStride(uint32_t stride) {
      m_vertexStride = stride;
    }

    DxvkBufferSliceHandle allocSlice() {
      std::unique_lock<sync::Spinlock> freeLock(m_freeMutex);

      // If no slices are available, swap the two free lists.
      if (unlikely(m_freeSlices.empty())) {
        std::unique_lock<sync::Spinlock> swapLock(m_swapMutex);
        std::swap(m_freeSlices, m_nextSlices);
      }

      // If there are still no slices available, create a new
      // backing buffer and add all slices to the free list.
      if (unlikely(m_freeSlices.empty())) {
        if (likely(!m_lazyAlloc)) {
          DxvkBufferHandle handle = allocBuffer(m_physSliceCount);

          for (uint32_t i = 0; i < m_physSliceCount; i++)
            pushSlice(handle, i);

          m_buffers.push_back(std::move(handle));
          m_physSliceCount = std::min(m_physSliceCount * 2, m_physSliceMaxCount);
        } else {
          for (uint32_t i = 1; i < m_physSliceCount; i++)
            pushSlice(m_buffer, i);

          m_lazyAlloc = false;
        }
      }

      // Take the first slice from the queue
      DxvkBufferSliceHandle result = m_freeSlices.back();
      m_freeSlices.pop_back();
      return result;
    }

    void freeSlice(const DxvkBufferSliceHandle& slice) {
      // Add slice to a separate free list to reduce lock contention.
      std::unique_lock<sync::Spinlock> swapLock(m_swapMutex);
      m_nextSlices.push_back(slice);
    }

    GlBufferStorage::Mode storageMode() const {
      return m_mode;
    }

  private:

    DxvkDevice*             m_device;
    DxvkBufferCreateInfo    m_info;
    VkMemoryPropertyFlags   m_memFlags;
    GlBufferStorage::Mode   m_mode;
    GLenum                  m_target;

    DxvkBufferHandle        m_buffer;
    DxvkBufferSliceHandle   m_physSlice;

    uint32_t                m_vertexStride = 0;

    alignas(CACHE_LINE_SIZE)
    sync::Spinlock          m_freeMutex;

    uint32_t                m_lazyAlloc = false;
    VkDeviceSize            m_physSliceLength   = 0;
    VkDeviceSize            m_physSliceStride   = 0;
    VkDeviceSize            m_sliceAlignment    = 0;
    VkDeviceSize            m_physSliceCount    = 1;
    VkDeviceSize            m_physSliceMaxCount = 1;

    std::vector<DxvkBufferHandle>       m_buffers;
    std::vector<DxvkBufferSliceHandle>  m_freeSlices;

    alignas(CACHE_LINE_SIZE)
    sync::Spinlock                      m_swapMutex;

    std::vector<DxvkBufferSliceHandle>  m_nextSlices;

    void pushSlice(const DxvkBufferHandle& handle, uint32_t index) {
      DxvkBufferSliceHandle slice;
      slice.handle = gl::toHandle<VkBuffer>(handle.storage.ptr());
      slice.length = m_physSliceLength;
      slice.offset = handle.storage->base() + m_physSliceStride * index;
      slice.mapPtr = handle.storage->mapPtr(slice.offset);
      m_freeSlices.push_back(slice);
    }

    DxvkBufferHandle allocBuffer(
            VkDeviceSize          sliceCount) const;

    VkDeviceSize computeSliceAlignment() const;

    GlBufferStorage::Mode pickMode() const;

    GLenum pickTarget() const;

  };


  /**
   * \brief Buffer slice
   */
  class DxvkBufferSlice {

  public:

    DxvkBufferSlice() { }

    DxvkBufferSlice(
      const Rc<DxvkBuffer>& buffer,
            VkDeviceSize    rangeOffset,
            VkDeviceSize    rangeLength)
    : m_buffer(buffer),
      m_offset(rangeOffset),
      m_length(rangeLength) { }

    explicit DxvkBufferSlice(const Rc<DxvkBuffer>& buffer)
    : DxvkBufferSlice(buffer, 0, buffer->info().size) { }

    DxvkBufferSlice(const DxvkBufferSlice& ) = default;
    DxvkBufferSlice(      DxvkBufferSlice&&) = default;

    DxvkBufferSlice& operator = (const DxvkBufferSlice& other) {
      if (m_buffer != other.m_buffer)
        m_buffer = other.m_buffer;
      m_offset = other.m_offset;
      m_length = other.m_length;
      return *this;
    }

    DxvkBufferSlice& operator = (DxvkBufferSlice&&) = default;

    size_t offset() const { return m_offset; }
    size_t length() const { return m_length; }

    const Rc<DxvkBuffer>& buffer() const {
      return m_buffer;
    }

    const DxvkBufferCreateInfo& bufferInfo() const {
      return m_buffer->info();
    }

    DxvkBufferSlice subSlice(VkDeviceSize offset, VkDeviceSize length) const {
      return DxvkBufferSlice(m_buffer, m_offset + offset, length);
    }

    bool defined() const {
      return m_buffer != nullptr;
    }

    VkMemoryPropertyFlags memFlags() const {
      return m_buffer != nullptr
        ? m_buffer->memFlags()
        : 0;
    }

    DxvkBufferSliceHandle getSliceHandle() const {
      return m_buffer != nullptr
        ? m_buffer->getSliceHandle(m_offset, m_length)
        : DxvkBufferSliceHandle();
    }

    void* mapPtr(VkDeviceSize offset) const  {
      return m_buffer != nullptr
        ? m_buffer->mapPtr(m_offset + offset)
        : nullptr;
    }

    bool matches(const DxvkBufferSlice& other) const {
      return this->m_buffer == other.m_buffer
          && this->m_offset == other.m_offset
          && this->m_length == other.m_length;
    }

    bool matchesBuffer(const DxvkBufferSlice& other) const {
      return this->m_buffer == other.m_buffer;
    }

    bool matchesRange(const DxvkBufferSlice& other) const {
      return this->m_offset == other.m_offset
          && this->m_length == other.m_length;
    }

  private:

    Rc<DxvkBuffer> m_buffer = nullptr;
    VkDeviceSize   m_offset = 0;
    VkDeviceSize   m_length = 0;

  };


  /**
   * \brief Buffer view
   */
  class DxvkBufferView : public DxvkResource {

  public:

    DxvkBufferView(
            DxvkDevice*               device,
      const Rc<DxvkBuffer>&           buffer,
      const DxvkBufferViewCreateInfo& info);

    ~DxvkBufferView();

    const DxvkBufferViewCreateInfo& info() const {
      return m_info;
    }

    const DxvkBufferCreateInfo& bufferInfo() const {
      return m_buffer->info();
    }

    const Rc<DxvkBuffer>& buffer() const {
      return m_buffer;
    }

    const DxvkFormatInfo* formatInfo() const {
      return imageFormatInfo(m_info.format);
    }

    VkDeviceSize elementCount() const {
      auto format = imageFormatInfo(m_info.format);
      return m_info.rangeLength / format->elementSize;
    }

    DxvkBufferSliceHandle getSliceHandle() const {
      return m_buffer->getSliceHandle(
        m_info.rangeOffset,
        m_info.rangeLength);
    }

    DxvkBufferSlice slice() const {
      return DxvkBufferSlice(m_buffer,
        m_info.rangeOffset,
        m_info.rangeLength);
    }

    GLuint glTexture(const DxvkBufferSliceHandle& slice);

    /**
     * \brief First element and element count of the view
     *
     * Relative to the start of the buffer texture returned by the
     * last \c glTexture call, which may begin before the view.
     */
    std::pair<int32_t, int32_t> glRange(const gl::Functions& gl, const DxvkBufferSliceHandle& slice) const;

  private:

    DxvkDevice*               m_device;
    Rc<DxvkBuffer>            m_buffer;
    DxvkBufferViewCreateInfo  m_info;

    GLuint                    m_texture = 0;
    DxvkBufferSliceHandle     m_slice   = { };
    VkDeviceSize textureBase(const gl::Functions& gl, const DxvkBufferSliceHandle& slice) const;

  };

}

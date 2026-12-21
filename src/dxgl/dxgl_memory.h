#pragma once

#include <memory>
#include <utility>
#include <vector>

#include "dxgl_include.h"

namespace dxvk {

  class DxvkDevice;

  /**
   * \brief Persistently mapped GL buffer that buffers take memory from
   */
  struct GlBufferChunk {
    GLuint        name    = 0;
    void*         mapPtr  = nullptr;
    VkDeviceSize  size    = 0;
    VkDeviceSize  used    = 0;

    /// Free ranges as offset and length, sorted by offset
    std::vector<std::pair<VkDeviceSize, VkDeviceSize>> freeRanges;
  };


  /**
   * \brief Range of a chunk
   */
  struct GlBufferAllocation {
    GlBufferChunk*  chunk  = nullptr;
    VkDeviceSize    offset = 0;
    VkDeviceSize    size   = 0;
  };


  /**
   * \brief Allocator for persistently mapped buffers
   *
   * Creating a GL buffer needs the GL thread, and a thread that waits
   * for it waits behind all work queued before. Like the Vulkan memory
   * allocator, buffers take ranges of larger chunks instead, and the GL
   * thread creates the next chunk ahead of time, so that allocations
   * only wait when a burst of them runs through all free memory.
   */
  class GlBufferAllocator {

  public:

    /// Chunk size, and how much free memory the allocator keeps ready
    static constexpr VkDeviceSize ChunkSize = VkDeviceSize(16) << 20;

    /// Larger buffers get a GL buffer of their own
    static constexpr VkDeviceSize MaxAllocationSize = VkDeviceSize(4) << 20;

    /**
     * \brief Creates the allocator
     *
     * \param [in] device Device
     * \param [in] hostCached Whether chunks live in memory that the
     *    CPU reads quickly, for buffers the GPU copies data into
     */
    GlBufferAllocator(DxvkDevice* device, bool hostCached);

    ~GlBufferAllocator();

    /**
     * \brief Allocates a range
     *
     * \param [in] size Size in bytes
     * \param [in] alignment Alignment of the offset, a power of two
     * \param [out] allocation The range
     * \returns \c false if the buffer needs a GL buffer of its own
     */
    bool alloc(
            VkDeviceSize          size,
            VkDeviceSize          alignment,
            GlBufferAllocation&   allocation);

    /**
     * \brief Returns a range to its chunk
     *
     * Only once the GPU no longer uses it, which holds for buffer
     * storage since command lists keep their buffers alive.
     * \param [in] allocation The range
     */
    void free(const GlBufferAllocation& allocation);

  private:

    DxvkDevice*                                 m_device;
    bool                                        m_hostCached;

    dxvk::mutex                                 m_mutex;
    std::vector<std::unique_ptr<GlBufferChunk>> m_chunks;
    bool                                        m_chunkPending = false;

    bool tryAlloc(
            VkDeviceSize          size,
            VkDeviceSize          alignment,
            GlBufferAllocation*   allocation);

    bool needsChunk() const;

    void createChunk();

    void requestChunk();

  };

}

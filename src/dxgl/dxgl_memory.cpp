#include <algorithm>

#include "dxgl_buffer.h"
#include "dxgl_device.h"
#include "dxgl_memory.h"
#include "dxgl_state.h"

namespace dxvk {

  GlBufferAllocator::GlBufferAllocator(DxvkDevice* device, bool hostCached)
  : m_device(device), m_hostCached(hostCached) {

  }


  GlBufferAllocator::~GlBufferAllocator() {
    // The GL thread is gone by now, its context took the buffers with it
  }


  bool GlBufferAllocator::alloc(
          VkDeviceSize          size,
          VkDeviceSize          alignment,
          GlBufferAllocation&   allocation) {
    if (size > MaxAllocationSize)
      return false;

    for (uint32_t i = 0; i < 2; i++) {
      bool success;

      { std::lock_guard<dxvk::mutex> lock(m_mutex);
        success = tryAlloc(size, alignment, &allocation);
      }

      if (success) {
        requestChunk();
        return true;
      }

      // Runs after the chunk asked for earlier, if any,
      // which may have room already
      m_device->runSync([this, size, alignment] (GlState&) {
        { std::lock_guard<dxvk::mutex> lock(m_mutex);

          if (tryAlloc(size, alignment, nullptr))
            return;
        }

        createChunk();
      });
    }

    return false;
  }


  void GlBufferAllocator::free(const GlBufferAllocation& allocation) {
    GlBufferChunk* release = nullptr;
    GLuint name = 0;

    { std::lock_guard<dxvk::mutex> lock(m_mutex);

      GlBufferChunk* chunk = allocation.chunk;
      auto& ranges = chunk->freeRanges;

      // Insert and merge with the neighbours
      auto next = std::lower_bound(ranges.begin(), ranges.end(),
        std::make_pair(allocation.offset, VkDeviceSize(0)));

      VkDeviceSize offset = allocation.offset;
      VkDeviceSize length = allocation.size;

      if (next != ranges.begin()) {
        auto prev = next - 1;

        if (prev->first + prev->second == offset) {
          offset = prev->first;
          length += prev->second;
          next = ranges.erase(prev);
        }
      }

      if (next != ranges.end() && offset + length == next->first) {
        length += next->second;
        next = ranges.erase(next);
      }

      ranges.insert(next, std::make_pair(offset, length));
      chunk->used -= allocation.size;

      // Release empty chunks as long as another one keeps free memory
      // ready, the Vulkan allocator also frees empty chunks
      if (!chunk->used) {
        VkDeviceSize freeElsewhere = 0;

        for (const auto& c : m_chunks) {
          if (c.get() != chunk)
            freeElsewhere += c->size - c->used;
        }

        if (freeElsewhere >= ChunkSize / 2) {
          for (auto i = m_chunks.begin(); i != m_chunks.end(); i++) {
            if (i->get() == chunk) {
              release = i->release();
              m_chunks.erase(i);
              break;
            }
          }
        }
      }
    }

    if (release) {
      name = release->name;
      VkDeviceSize size = release->size;
      delete release;

      m_device->notifyMemory(0, size);
      m_device->runAsync([name] (GlState& state) {
        state.gl.glDeleteBuffers(1, &name);
        state.forgetBuffer(name);
      });
    }
  }


  bool GlBufferAllocator::tryAlloc(
          VkDeviceSize          size,
          VkDeviceSize          alignment,
          GlBufferAllocation*   allocation) {
    for (const auto& chunk : m_chunks) {
      auto& ranges = chunk->freeRanges;

      for (auto i = ranges.begin(); i != ranges.end(); i++) {
        VkDeviceSize start = align(i->first, alignment);
        VkDeviceSize end = i->first + i->second;

        if (start + size > end)
          continue;

        // Without an allocation to fill, only check for room
        if (!allocation)
          return true;

        // Keep the padding before the range and the rest after it
        VkDeviceSize padding = start - i->first;
        VkDeviceSize rest = end - (start + size);

        allocation->chunk = chunk.get();
        allocation->offset = start;
        allocation->size = size;

        if (padding && rest) {
          i->second = padding;
          ranges.insert(i + 1, std::make_pair(start + size, rest));
        } else if (padding) {
          i->second = padding;
        } else if (rest) {
          i->first = start + size;
          i->second = rest;
        } else {
          ranges.erase(i);
        }

        chunk->used += size;
        return true;
      }
    }

    return false;
  }


  bool GlBufferAllocator::needsChunk() const {
    VkDeviceSize free = 0;

    for (const auto& chunk : m_chunks)
      free += chunk->size - chunk->used;

    return free < ChunkSize / 2;
  }


  void GlBufferAllocator::createChunk() {
    const gl::Functions& gl = m_device->gl();

    auto chunk = std::make_unique<GlBufferChunk>();
    chunk->size = ChunkSize;
    chunk->freeRanges.push_back(std::make_pair(VkDeviceSize(0), ChunkSize));

    GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_READ_BIT
                     | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;

    GLenum target = GlBufferStorage::transferTarget(gl);

    gl.glGenBuffers(1, &chunk->name);
    gl.glBindBuffer(target, chunk->name);
    GLbitfield storageFlags = flags | GL_DYNAMIC_STORAGE_BIT;

    if (m_hostCached)
      storageFlags |= GL_CLIENT_STORAGE_BIT;

    gl.glBufferStorage(target, GLsizeiptr(chunk->size), nullptr, storageFlags);

    chunk->mapPtr = gl.glMapBufferRange(target, 0, GLsizeiptr(chunk->size), flags);

    if (!chunk->mapPtr)
      throw DxvkError("GL: Failed to map buffer chunk");

    m_device->notifyMemory(chunk->size, 0);

    std::lock_guard<dxvk::mutex> lock(m_mutex);
    m_chunks.push_back(std::move(chunk));
    m_chunkPending = false;
  }


  void GlBufferAllocator::requestChunk() {
    { std::lock_guard<dxvk::mutex> lock(m_mutex);

      if (m_chunkPending || !needsChunk())
        return;

      m_chunkPending = true;
    }

    m_device->runAsync([this] (GlState&) {
      createChunk();
    });
  }

}

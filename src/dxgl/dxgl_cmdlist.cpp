#include "dxgl_cmdlist.h"
#include "dxgl_device.h"
#include "dxgl_state.h"

namespace dxvk {

  DxvkCommandList::DxvkCommandList(DxvkDevice* device)
  : m_device(device) {

  }


  DxvkCommandList::~DxvkCommandList() {
    destroyCommands();

    for (char* block : m_blocks)
      _aligned_free(block);

    // Unsubmitted lists still hold references from recording.
    for (const auto& resource : m_resources)
      resource.first->release(resource.second);

    for (const auto& entry : m_objects)
      entry.release(entry.object);
  }


  void DxvkCommandList::execute(GlState& state) {
    for (GlCmd* cmd = m_head; cmd; cmd = cmd->next())
      cmd->exec(state);

    destroyCommands();
  }


  void DxvkCommandList::notifyCompleted() {
    for (const auto& query : m_queries)
      query->resolveGl();

    for (const auto& event : m_events)
      event->signal();

    for (const auto& slice : m_bufferSlices)
      slice.first->freeSlice(slice.second);

    for (const auto& signal : m_signals)
      signal.first->signal(signal.second);

    for (const auto& fence : m_fences)
      fence.first->signal(fence.second);

    for (const auto& resource : m_resources)
      resource.first->release(resource.second);

    m_queries.clear();
    m_events.clear();
    m_signals.clear();
    m_fences.clear();
    m_resources.clear();
    for (const auto& entry : m_objects)
      entry.release(entry.object);

    m_objects.clear();
    m_bufferSlices.clear();
  }


  void* DxvkCommandList::alloc(size_t size, size_t alignment) {
    m_blockOffset = align(m_blockOffset, alignment);

    if (unlikely(m_blockOffset + size > BlockSize || m_blocks.empty())) {
      size_t blockSize = std::max(size, size_t(BlockSize));
      m_blocks.push_back(reinterpret_cast<char*>(_aligned_malloc(blockSize, 64)));
      m_blockOffset = 0;
    }

    void* result = m_blocks.back() + m_blockOffset;
    m_blockOffset += size;
    return result;
  }


  void DxvkCommandList::destroyCommands() {
    GlCmd* cmd = m_head;

    while (cmd) {
      GlCmd* next = cmd->next();
      cmd->~GlCmd();
      cmd = next;
    }

    m_head = nullptr;
    m_tail = nullptr;
    m_commandCount = 0;
  }

}

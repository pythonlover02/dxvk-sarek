#include "dxgl_fence.h"

namespace dxvk {

  DxvkFence::DxvkFence(
          DxvkDevice*           device,
    const DxvkFenceCreateInfo&  info)
  : m_value(info.initialValue) {
    if (info.sharedType != VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_FLAG_BITS_MAX_ENUM)
      Logger::warn("GL: Shared fences not supported");
  }


  DxvkFence::~DxvkFence() {

  }


  void DxvkFence::enqueueWait(uint64_t value, DxvkFenceEvent&& event) {
    std::unique_lock<dxvk::mutex> lock(m_mutex);

    if (value <= m_value.load()) {
      lock.unlock();
      event();
      return;
    }

    m_waits.emplace_back(value, std::move(event));
  }


  void DxvkFence::signal(uint64_t value) {
    std::vector<DxvkFenceEvent> ready;

    { std::lock_guard<dxvk::mutex> lock(m_mutex);
      m_value.store(value);

      for (auto i = m_waits.begin(); i != m_waits.end(); ) {
        if (i->first <= value) {
          ready.push_back(std::move(i->second));
          i = m_waits.erase(i);
        } else {
          i++;
        }
      }
    }

    for (auto& event : ready)
      event();
  }

}

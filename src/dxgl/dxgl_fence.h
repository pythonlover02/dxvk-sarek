#pragma once

#include <functional>
#include <vector>

#include "../dxvk/dxvk_resource.h"

#include "../util/thread.h"

namespace dxvk {

  class DxvkDevice;
  class DxvkFence;

  using DxvkFenceEvent = std::function<void ()>;

  struct DxvkFenceCreateInfo {
    uint64_t        initialValue = 0;
    VkExternalSemaphoreHandleTypeFlagBits sharedType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_FLAG_BITS_MAX_ENUM;
    union {
      HANDLE        sharedHandle = INVALID_HANDLE_VALUE;
      void*         dummy;
    };
  };


  struct DxvkFenceValuePair {
    DxvkFenceValuePair() { }
    DxvkFenceValuePair(Rc<DxvkFence>&& fence_, uint64_t value_)
    : fence(std::move(fence_)), value(value_) { }
    DxvkFenceValuePair(const Rc<DxvkFence>& fence_, uint64_t value_)
    : fence(fence_), value(value_) { }

    Rc<DxvkFence> fence;
    uint64_t value;
  };


  /**
   * \brief Fence
   *
   * GL has one queue per device, so a fence only needs to
   * remember the last value a completed command list set.
   */
  class DxvkFence : public RcObject {

  public:

    DxvkFence(
            DxvkDevice*           device,
      const DxvkFenceCreateInfo&  info);

    ~DxvkFence();

    uint64_t getValue() {
      return m_value.load();
    }

    void enqueueWait(uint64_t value, DxvkFenceEvent&& event);

    void signal(uint64_t value);

    HANDLE sharedHandle() const {
      return INVALID_HANDLE_VALUE;
    }

  private:

    dxvk::mutex                 m_mutex;
    std::atomic<uint64_t>       m_value;
    std::vector<std::pair<uint64_t, DxvkFenceEvent>> m_waits;

  };

}

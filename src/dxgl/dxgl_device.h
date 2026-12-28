#pragma once

#include <condition_variable>
#include <functional>
#include <deque>
#include <queue>

#include "../dxvk/dxvk_constant_state.h"
#include "../dxvk/dxvk_options.h"
#include "../dxvk/dxvk_shader.h"
#include "../dxvk/dxvk_stats.h"

#include "dxgl_adapter.h"
#include "dxgl_buffer.h"
#include "dxgl_cmdlist.h"
#include "dxgl_context.h"
#include "dxgl_fence.h"
#include "dxgl_image.h"
#include "dxgl_instance.h"
#include "dxgl_objects.h"
#include "dxgl_presenter.h"

namespace dxvk {

  class GlState;

  struct DxvkDeviceQueue {
    VkQueue   queueHandle = VK_NULL_HANDLE;
    uint32_t  queueFamily = 0;
    uint32_t  queueIndex  = 0;
  };

  struct DxvkDeviceQueueSet {
    DxvkDeviceQueue graphics;
    DxvkDeviceQueue transfer;
  };

  struct DxvkDeviceOptions {
    uint32_t maxNumDynamicUniformBuffers = 0;
    uint32_t maxNumDynamicStorageBuffers = 0;
  };

  struct DxvkDevicePerfHints {
    VkBool32 preferFbDepthStencilCopy : 1;
    VkBool32 preferFbResolve          : 1;
  };

  struct DxvkSubmitStatus {
    std::atomic<VkResult> result = { VK_SUCCESS };
  };

  struct DxvkMemoryStats {
    VkDeviceSize memoryAllocated = 0;
    VkDeviceSize memoryUsed      = 0;
    VkDeviceSize memoryBudget    = 0;
  };


  /**
   * \brief GL device
   */
  class DxvkDevice : public RcObject {

  public:

    DxvkDevice(
      const Rc<DxvkInstance>&   instance,
      const Rc<DxvkAdapter>&    adapter);

    ~DxvkDevice();

    Rc<vk::DeviceFn> vkd() const {
      return nullptr;
    }

    VkDevice handle() const {
      return VK_NULL_HANDLE;
    }

    const DxvkOptions& config() const {
      return m_options;
    }

    const DxvkDeviceQueueSet& queues() const {
      return m_queues;
    }

    bool hasDedicatedTransferQueue() const {
      return false;
    }

    Rc<DxvkInstance> instance() const {
      return m_instance;
    }

    Rc<DxvkAdapter> adapter() const {
      return m_adapter;
    }

    const DxvkDeviceExtensions& extensions() const {
      return m_extensions;
    }

    const DxvkDeviceFeatures& features() const {
      return m_adapter->features();
    }

    const DxvkDeviceInfo& properties() const {
      return m_adapter->devicePropertiesExt();
    }

    VkResult getDeviceStatus() const {
      return VK_SUCCESS;
    }

    bool isUnifiedMemoryArchitecture() const {
      return false;
    }

    DxvkFramebufferSize getDefaultFramebufferSize() const;

    VkPipelineStageFlags getShaderPipelineStages() const;

    DxvkDeviceOptions options() const {
      return DxvkDeviceOptions();
    }

    DxvkDevicePerfHints perfHints() const {
      return DxvkDevicePerfHints();
    }

    const gl::Functions& gl() const {
      return m_adapter->glInfo();
    }

    Rc<DxvkCommandList> createCommandList();

    Rc<DxvkContext> createContext();

    Rc<DxvkGpuEvent> createGpuEvent();

    Rc<DxvkGpuQuery> createGpuQuery(
            VkQueryType           type,
            VkQueryControlFlags   flags,
            uint32_t              index);

    Rc<DxvkBuffer> createBuffer(
      const DxvkBufferCreateInfo& createInfo,
            VkMemoryPropertyFlags memoryType);

    Rc<DxvkBufferView> createBufferView(
      const Rc<DxvkBuffer>&           buffer,
      const DxvkBufferViewCreateInfo& createInfo);

    Rc<DxvkImage> createImage(
      const DxvkImageCreateInfo&  createInfo,
            VkMemoryPropertyFlags memoryType);

    Rc<DxvkImage> createImageFromVkImage(
      const DxvkImageCreateInfo&  createInfo,
            VkImage               image);

    Rc<DxvkImageView> createImageView(
      const Rc<DxvkImage>&            image,
      const DxvkImageViewCreateInfo&  createInfo);

    Rc<DxvkSampler> createSampler(
      const DxvkSamplerCreateInfo&  createInfo);

    DxvkStatCounters getStatCounters();

    /**
     * \brief Counts programs for the HUD
     *
     * \param [in] compute Whether the program is a compute one
     * \param [in] count Programs created, negative when deleted
     */
    void countPrograms(bool compute, int32_t count) {
      (compute ? m_computePrograms : m_graphicsPrograms) += count;
    }

    DxvkMemoryStats getMemoryStats(uint32_t heap);

    uint32_t getCurrentFrameId() const;

    void initResources();

    void registerShader(
      const Rc<DxvkShader>&         shader);

    void presentImage(
      const Rc<vk::Presenter>&      presenter,
            DxvkSubmitStatus*       status);

    void submitCommandList(
      const Rc<DxvkCommandList>&    commandList,
            VkSemaphore             waitSync,
            VkSemaphore             wakeSync);

    void lockSubmission() {
      m_submissionLock.lock();
    }

    void unlockSubmission() {
      m_submissionLock.unlock();
    }

    Rc<DxvkFence> createFence(
      const DxvkFenceCreateInfo& fenceInfo) {
      return new DxvkFence(this, fenceInfo);
    }

    uint32_t pendingSubmissions() const {
      return m_pending.load();
    }

    void addStatCtr(DxvkStatCounter counter, uint64_t value) {
      std::lock_guard<sync::Spinlock> lock(m_statLock);
      m_statCounters.addCtr(counter, value);
    }

    VkResult waitForSubmission(DxvkSubmitStatus* status);

    void waitForResource(const Rc<DxvkResource>& resource, DxvkAccess access);

    void waitForIdle();

    void runSync(const std::function<void(GlState&)>& fn);

    void runAsync(std::function<void(GlState&)>&& fn);

    void notifyMemory(VkDeviceSize allocated, VkDeviceSize freed) {
      m_memoryAllocated += allocated;
      m_memoryAllocated -= freed;
    }

    void notifyMemoryUse(VkDeviceSize used, VkDeviceSize released) {
      m_memoryUsed += used;
      m_memoryUsed -= released;
    }

    GlBufferAllocator& bufferAllocator(bool hostCached) {
      return hostCached ? *m_cachedBufferAllocator : *m_bufferAllocator;
    }

    bool isGlThread() const;

    /**
     * \brief Polls a query until the GPU has its results
     *
     * GL thread only.
     * \param [in] query Query that just ended
     * \param [in] revision Its revision
     */
    void trackPendingQuery(DxvkGpuQuery* query, uint64_t revision) {
      m_pendingQueries.push_back({ query, revision });
    }

  private:

    struct QueueEntry {
      Rc<DxvkCommandList>               cmdList;
      Rc<vk::Presenter>                 presenter;
      DxvkSubmitStatus*                 status = nullptr;
      std::function<void(GlState&)>     fn;
      bool                              sync   = false;
    };

    struct PendingEntry {
      Rc<DxvkCommandList> cmdList;
      GLsync              fence = nullptr;
    };

    DxvkOptions                 m_options;
    Rc<DxvkInstance>            m_instance;
    Rc<DxvkAdapter>             m_adapter;
    DxvkDeviceExtensions        m_extensions;
    DxvkDeviceQueueSet          m_queues;

    sync::Spinlock              m_statLock;
    DxvkStatCounters            m_statCounters;

    dxvk::mutex                 m_submissionLock;

    std::atomic<VkDeviceSize>   m_memoryAllocated = { 0ull };
    std::atomic<VkDeviceSize>   m_memoryUsed      = { 0ull };

    std::unique_ptr<GlBufferAllocator> m_bufferAllocator;
    std::unique_ptr<GlBufferAllocator> m_cachedBufferAllocator;
    std::atomic<uint32_t>       m_pending         = { 0u };
    std::atomic<uint32_t>       m_frameId         = { 0u };
    std::atomic<int32_t>        m_graphicsPrograms = { 0 };
    std::atomic<int32_t>        m_computePrograms  = { 0 };

    dxvk::mutex                 m_queueMutex;
    dxvk::condition_variable    m_queueCond;
    HANDLE                      m_queueEvent = nullptr;
    dxvk::condition_variable    m_completionCond;
    std::queue<QueueEntry>      m_queue;
    uint64_t                    m_queueSubmitted  = 0;
    uint64_t                    m_queueExecuted   = 0;
    uint64_t                    m_queueCompleted  = 0;
    bool                        m_stopped         = false;

    std::vector<PendingEntry>   m_pendingLists;

    struct PendingQuery {
      Rc<DxvkGpuQuery>  query;
      uint64_t          revision;
    };

    std::deque<PendingQuery>    m_pendingQueries;

    dxvk::thread                m_thread;
    DWORD                       m_threadId = 0;

    GlState*                    m_state = nullptr;

    void threadFunc();

    void pumpMessages();

    void executeEntry(QueueEntry& entry);

    void processCompletions(bool wait);

    void enqueue(QueueEntry&& entry);

  };

}

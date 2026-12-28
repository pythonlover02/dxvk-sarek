#include "dxgl_device.h"
#include "dxgl_state.h"

namespace dxvk {

  DxvkDevice::DxvkDevice(
    const Rc<DxvkInstance>&   instance,
    const Rc<DxvkAdapter>&    adapter)
  : m_options   (instance->options()),
    m_instance  (instance),
    m_adapter   (adapter) {
    // The presenter only sees the queue handle, so stash the device there.
    m_queues.graphics.queueHandle = gl::toHandle<VkQueue>(this);
    m_queues.transfer = m_queues.graphics;

    m_options.logUnsupported(m_adapter->features().core.features, "GL: ");

    if (m_options.presentMode == VK_PRESENT_MODE_FIFO_RELAXED_KHR && !gl().features.swapControlTear)
      Logger::warn("GL: Present mode fifo_relaxed needs WGL_EXT_swap_control_tear, using fifo");

    m_bufferAllocator = std::make_unique<GlBufferAllocator>(this, false);
    m_cachedBufferAllocator = std::make_unique<GlBufferAllocator>(this, true);

    std::string error;
    bool ready = false;

    m_queueEvent = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);

    if (!m_queueEvent)
      throw DxvkError("GL: Failed to create queue event");

    m_thread = dxvk::thread([this, &error, &ready] {
      env::setThreadName("dxvk-gl");
      m_threadId = ::GetCurrentThreadId();

      try {
        m_state = new GlState(this);
      } catch (const DxvkError& e) {
        error = e.message();
      }

      {
        std::lock_guard<dxvk::mutex> lock(m_queueMutex);
        ready = true;
      }

      m_completionCond.notify_all();

      if (m_state)
        threadFunc();
    });

    std::unique_lock<dxvk::mutex> lock(m_queueMutex);
    m_completionCond.wait(lock, [&ready] { return ready; });

    if (!m_state) {
      lock.unlock();
      m_thread.join();
      ::CloseHandle(m_queueEvent);
      throw DxvkError(str::format("GL: Failed to create device: ", error));
    }

    // The frontends look for these under their Vulkan names, the shaders
    // get the GL equivalents from the translator
    if (gl().features.viewportLayerArray)
      m_extensions.extShaderViewportIndexLayer.enable(1);

    if (gl().features.stencilExport)
      m_extensions.extShaderStencilExport.enable(1);

    Logger::info(str::format("GL: Device created, mode: ", gl::Functions::modeName(gl().mode)));
  }


  DxvkDevice::~DxvkDevice() {
    if (m_state)
      waitForIdle();

    { std::lock_guard<dxvk::mutex> lock(m_queueMutex);
      m_stopped = true;
    }

    m_queueCond.notify_all();
    ::SetEvent(m_queueEvent);

    if (m_thread.joinable())
      m_thread.join();

    ::CloseHandle(m_queueEvent);
  }


  void DxvkDevice::pumpMessages() {
    MSG msg;

    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      ::TranslateMessage(&msg);
      ::DispatchMessageW(&msg);
    }
  }


  bool DxvkDevice::isGlThread() const {
    return ::GetCurrentThreadId() == m_threadId;
  }


  DxvkFramebufferSize DxvkDevice::getDefaultFramebufferSize() const {
    uint32_t size = uint32_t(gl().maxTextureSize);
    return DxvkFramebufferSize { size, size, 1 };
  }


  VkPipelineStageFlags DxvkDevice::getShaderPipelineStages() const {
    VkPipelineStageFlags result = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT
                                | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;

    if (gl().features.computeShader)
      result |= VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;

    return result;
  }


  Rc<DxvkCommandList> DxvkDevice::createCommandList() {
    return new DxvkCommandList(this);
  }


  Rc<DxvkContext> DxvkDevice::createContext() {
    return new DxvkContext(this);
  }


  Rc<DxvkGpuEvent> DxvkDevice::createGpuEvent() {
    return new DxvkGpuEvent();
  }


  Rc<DxvkGpuQuery> DxvkDevice::createGpuQuery(
          VkQueryType           type,
          VkQueryControlFlags   flags,
          uint32_t              index) {
    return new DxvkGpuQuery(this, type, flags, index);
  }


  Rc<DxvkBuffer> DxvkDevice::createBuffer(
    const DxvkBufferCreateInfo& createInfo,
          VkMemoryPropertyFlags memoryType) {
    return new DxvkBuffer(this, createInfo, memoryType);
  }


  Rc<DxvkBufferView> DxvkDevice::createBufferView(
    const Rc<DxvkBuffer>&           buffer,
    const DxvkBufferViewCreateInfo& createInfo) {
    return new DxvkBufferView(this, buffer, createInfo);
  }


  Rc<DxvkImage> DxvkDevice::createImage(
    const DxvkImageCreateInfo&  createInfo,
          VkMemoryPropertyFlags memoryType) {
    return new DxvkImage(this, createInfo, memoryType, DxvkImage::OwnedStorage());
  }


  Rc<DxvkImage> DxvkDevice::createImageFromVkImage(
    const DxvkImageCreateInfo&  createInfo,
          VkImage               image) {
    return new DxvkImage(this, createInfo, image);
  }


  Rc<DxvkImageView> DxvkDevice::createImageView(
    const Rc<DxvkImage>&            image,
    const DxvkImageViewCreateInfo&  createInfo) {
    return new DxvkImageView(nullptr, image, createInfo);
  }


  Rc<DxvkSampler> DxvkDevice::createSampler(
    const DxvkSamplerCreateInfo&  createInfo) {
    return new DxvkSampler(this, createInfo);
  }


  DxvkStatCounters DxvkDevice::getStatCounters() {
    DxvkStatCounters result;

    { std::lock_guard<sync::Spinlock> lock(m_statLock);
      result = m_statCounters;
    }

    // Programs stand in for pipelines, one per shader set and state key
    result.setCtr(DxvkStatCounter::PipeCountGraphics, uint64_t(m_graphicsPrograms.load()));
    result.setCtr(DxvkStatCounter::PipeCountCompute,  uint64_t(m_computePrograms.load()));
    return result;
  }


  DxvkMemoryStats DxvkDevice::getMemoryStats(uint32_t heap) {
    DxvkMemoryStats result;

    if (heap == 0) {
      result.memoryAllocated = m_memoryAllocated.load();
      result.memoryUsed      = m_memoryUsed.load();
      result.memoryBudget    = VkDeviceSize(gl().videoMemoryMb) << 20;
    }

    return result;
  }


  uint32_t DxvkDevice::getCurrentFrameId() const {
    return m_frameId.load();
  }


  void DxvkDevice::initResources() {

  }


  void DxvkDevice::registerShader(const Rc<DxvkShader>& shader) {

  }


  void DxvkDevice::presentImage(
    const Rc<vk::Presenter>&      presenter,
          DxvkSubmitStatus*       status) {
    status->result = VK_NOT_READY;

    QueueEntry entry;
    entry.presenter = presenter;
    entry.status    = status;
    enqueue(std::move(entry));

    m_frameId += 1;
  }


  void DxvkDevice::submitCommandList(
    const Rc<DxvkCommandList>&    commandList,
          VkSemaphore             waitSync,
          VkSemaphore             wakeSync) {
    QueueEntry entry;
    entry.cmdList = commandList;
    enqueue(std::move(entry));

    std::lock_guard<sync::Spinlock> lock(m_statLock);
    m_statCounters.addCtr(DxvkStatCounter::QueueSubmitCount, 1);
  }


  VkResult DxvkDevice::waitForSubmission(DxvkSubmitStatus* status) {
    std::unique_lock<dxvk::mutex> lock(m_queueMutex);

    m_completionCond.wait(lock, [status] {
      return status->result.load() != VK_NOT_READY;
    });

    return status->result.load();
  }


  void DxvkDevice::waitForResource(const Rc<DxvkResource>& resource, DxvkAccess access) {
    if (!resource->isInUse(access))
      return;

    auto t0 = dxvk::high_resolution_clock::now();

    { std::unique_lock<dxvk::mutex> lock(m_queueMutex);

      m_completionCond.wait(lock, [&resource, access] {
        return !resource->isInUse(access);
      });
    }

    auto t1 = dxvk::high_resolution_clock::now();
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0);

    std::lock_guard<sync::Spinlock> lock(m_statLock);
    m_statCounters.addCtr(DxvkStatCounter::GpuSyncCount, 1);
    m_statCounters.addCtr(DxvkStatCounter::GpuSyncTicks, us.count());
  }


  void DxvkDevice::waitForIdle() {
    if (isGlThread())
      return;

    std::unique_lock<dxvk::mutex> lock(m_queueMutex);

    m_completionCond.wait(lock, [this] {
      return m_queueCompleted == m_queueSubmitted;
    });
  }


  void DxvkDevice::runSync(const std::function<void(GlState&)>& fn) {
    if (isGlThread()) {
      fn(*m_state);
      return;
    }

    bool done = false;

    QueueEntry entry;
    entry.sync = true;
    entry.fn = [&fn, &done, this] (GlState& state) {
      fn(state);

      std::lock_guard<dxvk::mutex> lock(m_queueMutex);
      done = true;
    };

    auto t0 = dxvk::high_resolution_clock::now();
    enqueue(std::move(entry));

    { std::unique_lock<dxvk::mutex> lock(m_queueMutex);
      m_completionCond.wait(lock, [&done] { return done; });
    }

    // Waits behind everything queued before, like a GPU sync
    auto t1 = dxvk::high_resolution_clock::now();
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0);

    std::lock_guard<sync::Spinlock> lock(m_statLock);
    m_statCounters.addCtr(DxvkStatCounter::GpuSyncCount, 1);
    m_statCounters.addCtr(DxvkStatCounter::GpuSyncTicks, us.count());
  }


  void DxvkDevice::runAsync(std::function<void(GlState&)>&& fn) {
    if (isGlThread()) {
      fn(*m_state);
      return;
    }

    QueueEntry entry;
    entry.fn = std::move(fn);
    enqueue(std::move(entry));
  }


  void DxvkDevice::enqueue(QueueEntry&& entry) {
    { std::lock_guard<dxvk::mutex> lock(m_queueMutex);

      // No GL thread left to clean up after.
      if (m_stopped)
        return;

      m_queue.push(std::move(entry));
      m_queueSubmitted += 1;
      m_pending += 1;
    }

    m_queueCond.notify_one();
    ::SetEvent(m_queueEvent);
  }


  void DxvkDevice::threadFunc() {
    while (true) {
      QueueEntry entry;

      { std::unique_lock<dxvk::mutex> lock(m_queueMutex);

        // Keep polling while lists are pending on the GPU.
        while (m_queue.empty() && !m_stopped) {
          if (m_pendingLists.empty()) {
            // The context window belongs to this thread. Messages sent
            // to it block the sender until this thread looks at them,
            // so wait for messages as well as for work.
            lock.unlock();
            pumpMessages();
            ::MsgWaitForMultipleObjectsEx(1, &m_queueEvent, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            lock.lock();
          } else {
            lock.unlock();
            processCompletions(true);
            lock.lock();
          }
        }

        if (m_queue.empty() && m_stopped)
          break;

        entry = std::move(m_queue.front());
        m_queue.pop();
      }

      executeEntry(entry);
      processCompletions(false);
      pumpMessages();
    }

    ::glFinish();

    while (!m_pendingLists.empty())
      processCompletions(true);

    delete m_state;
    m_state = nullptr;
  }


  void DxvkDevice::executeEntry(QueueEntry& entry) {
    const gl::Functions& gl = this->gl();

    if (entry.fn) {
      entry.fn(*m_state);

      { std::lock_guard<dxvk::mutex> lock(m_queueMutex);
        m_queueCompleted += 1;
        m_pending -= 1;
      }

      m_completionCond.notify_all();
      return;
    }

    if (entry.cmdList != nullptr) {
      entry.cmdList->execute(*m_state);

      PendingEntry pending;
      pending.cmdList = std::move(entry.cmdList);

      if (gl.features.sync)
        pending.fence = gl.glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);

      ::glFlush();
      m_pendingLists.push_back(std::move(pending));

      { std::lock_guard<dxvk::mutex> lock(m_queueMutex);
        m_pending -= 1;
      }

      m_completionCond.notify_all();
      return;
    }

    if (entry.presenter != nullptr) {
      VkResult result = entry.presenter->presentGl(*m_state);
      entry.status->result = result;

      { std::lock_guard<dxvk::mutex> lock(m_queueMutex);
        m_queueCompleted += 1;
        m_pending -= 1;
      }

      m_completionCond.notify_all();
    }
  }


  void DxvkDevice::processCompletions(bool wait) {
    const gl::Functions& gl = this->gl();

    bool completedAny = false;

    while (!m_pendingLists.empty()) {
      PendingEntry& oldest = m_pendingLists.front();
      bool signaled = false;

      if (oldest.fence) {
        GLuint64 timeout = wait && !completedAny ? 1000000ull : 0ull;
        GLenum status = gl.glClientWaitSync(oldest.fence, GL_SYNC_FLUSH_COMMANDS_BIT, timeout);
        signaled = status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED;

        if (status == GL_WAIT_FAILED) {
          Logger::err("GL: Fence wait failed");
          signaled = true;
        }
      } else {
        // No sync objects, glFinish is all we have.
        if (!wait)
          break;

        ::glFinish();
        signaled = true;
      }

      if (!signaled)
        break;

      if (oldest.fence)
        gl.glDeleteSync(oldest.fence);

      oldest.cmdList->notifyCompleted();

      { std::lock_guard<sync::Spinlock> lock(m_statLock);
        m_statCounters.merge(oldest.cmdList->statCounters());
      }

      m_pendingLists.erase(m_pendingLists.begin());
      completedAny = true;

      { std::lock_guard<dxvk::mutex> lock(m_queueMutex);
        m_queueCompleted += 1;
      }
    }

    // The GPU finishes queries in order, so stop at the first one
    // that is still running
    while (!m_pendingQueries.empty()) {
      const PendingQuery& pending = m_pendingQueries.front();

      if (!pending.query->tryResolveGl(pending.revision))
        break;

      m_pendingQueries.pop_front();
    }

    if (completedAny)
      m_completionCond.notify_all();
  }

}

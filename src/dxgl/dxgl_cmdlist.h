#pragma once

#include <utility>
#include <vector>

#include "../dxvk/dxvk_resource.h"
#include "../dxvk/dxvk_stats.h"

#include "dxgl_buffer.h"
#include "dxgl_fence.h"
#include "dxgl_objects.h"

namespace dxvk {

  class GlState;

  /**
   * \brief Recorded GL command
   */
  class GlCmd {

  public:

    virtual ~GlCmd() { }

    virtual void exec(GlState& state) = 0;

    GlCmd* next() const { return m_next; }

    void setNext(GlCmd* next) { m_next = next; }

  private:

    GlCmd* m_next = nullptr;

  };


  template<typename T>
  class alignas(16) GlTypedCmd : public GlCmd {

  public:

    GlTypedCmd(T&& cmd)
    : m_command(std::move(cmd)) { }

    GlTypedCmd             (GlTypedCmd&&) = delete;
    GlTypedCmd& operator = (GlTypedCmd&&) = delete;

    void exec(GlState& state) {
      m_command(state);
    }

  private:

    T m_command;

  };


  /**
   * \brief Command list
   */
  class DxvkCommandList : public RcObject {
    constexpr static size_t BlockSize = 65536;
  public:

    DxvkCommandList(DxvkDevice* device);

    ~DxvkCommandList();

    template<typename T>
    void record(T&& command) {
      using CmdType = GlTypedCmd<std::decay_t<T>>;
      void* data = alloc(sizeof(CmdType), alignof(CmdType));
      auto cmd = new (data) CmdType(std::forward<T>(command));

      if (m_tail)
        m_tail->setNext(cmd);
      else
        m_head = cmd;

      m_tail = cmd;
      m_commandCount += 1;
    }

    void trackResource(const Rc<DxvkResource>& resource, DxvkAccess access) {
      resource->acquire(access);
      m_resources.emplace_back(resource, access);
    }

    // RcObject has no virtual destructor, so keep the real type around
    // for the last release instead of deleting through the base.
    template<typename T>
    void trackObject(const Rc<T>& object) {
      if (object == nullptr)
        return;

      object->incRef();
      m_objects.push_back({ object.ptr(), [] (RcObject* o) {
        if (!o->decRef())
          delete static_cast<T*>(o);
      } });
    }

    void freeBufferSlice(const Rc<DxvkBuffer>& buffer, const DxvkBufferSliceHandle& slice) {
      m_bufferSlices.emplace_back(buffer, slice);
    }

    void queueSignal(const Rc<sync::Signal>& signal, uint64_t value) {
      m_signals.emplace_back(signal, value);
    }

    void queueFenceSignal(const Rc<DxvkFence>& fence, uint64_t value) {
      m_fences.emplace_back(fence, value);
    }

    void trackGpuEvent(const Rc<DxvkGpuEvent>& event) {
      m_events.push_back(event);
    }

    void trackQuery(const Rc<DxvkGpuQuery>& query) {
      m_queries.push_back(query);
    }

    void addStatCtr(DxvkStatCounter counter, uint64_t value) {
      m_statCounters.addCtr(counter, value);
    }

    const DxvkStatCounters& statCounters() const {
      return m_statCounters;
    }

    bool empty() const {
      return !m_commandCount;
    }

    void execute(GlState& state);

    void notifyCompleted();

  private:

    DxvkDevice*           m_device;

    std::vector<char*>    m_blocks;
    size_t                m_blockOffset = BlockSize;

    GlCmd*                m_head = nullptr;
    GlCmd*                m_tail = nullptr;
    size_t                m_commandCount = 0;

    std::vector<std::pair<Rc<DxvkResource>, DxvkAccess>> m_resources;
    struct TrackedObject {
      RcObject* object;
      void (*release)(RcObject*);
    };

    std::vector<TrackedObject>                           m_objects;
    std::vector<std::pair<Rc<sync::Signal>, uint64_t>>   m_signals;
    std::vector<Rc<DxvkGpuEvent>>                        m_events;
    std::vector<std::pair<Rc<DxvkFence>, uint64_t>>      m_fences;
    std::vector<Rc<DxvkGpuQuery>>                        m_queries;
    std::vector<std::pair<Rc<DxvkBuffer>, DxvkBufferSliceHandle>> m_bufferSlices;

    DxvkStatCounters      m_statCounters;

    void* alloc(size_t size, size_t alignment);

    void destroyCommands();

  };

}

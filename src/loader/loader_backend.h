#pragma once

#include <atomic>
#include <string>

#include "../util/util_env.h"
#include "../util/log/log.h"
#include "../util/thread.h"

namespace dxvk {

  /**
   * \brief Rendering backend
   */
  enum class LoaderBackend : uint32_t {
    Auto,
    Vulkan,
    OpenGL,
  };


  /**
   * \brief Backend selection
   *
   * Lives in the Vulkan build of a DLL. The Vulkan backend is the
   * DLL itself, only the OpenGL backend is loaded from a second
   * DLL, so apps see the same module layout as plain DXVK.
   */
  class LoaderBackendSelector {

  public:

    using QueryProc = LoaderBackend (*)();

    LoaderBackendSelector(const char* apiName, QueryProc query = nullptr);

    ~LoaderBackendSelector();

    /**
     * \brief Checks whether calls go to the OpenGL DLL
     */
    bool useOpenGL() {
      return getBackend() == LoaderBackend::OpenGL;
    }

    /**
     * \brief Checks whether calls already go to the OpenGL DLL
     *
     * Does not select a backend. Used by the exports that apps
     * can call before creating anything, which keeps the Vulkan
     * path free of any extra work.
     */
    bool selectedOpenGL() const {
      return m_loaded.load(std::memory_order_acquire)
          && m_backend == LoaderBackend::OpenGL;
    }

    /**
     * \brief Looks up an export of the OpenGL DLL
     * \returns The export, or \c nullptr if the DLL failed to load
     */
    void* getGlProc(const char* name);

    void* getGlProc(uint16_t ordinal);

    LoaderBackend getBackend();

  private:

    std::string       m_apiName;
    QueryProc         m_query;
    dxvk::mutex       m_mutex;
    HMODULE           m_module  = nullptr;
    LoaderBackend     m_backend = LoaderBackend::Auto;
    std::atomic<bool> m_loaded  = { false };

    void ensureLoaded();

    void loadBackend();

    HMODULE loadGlModule() const;

    LoaderBackend selectBackend() const;

    static LoaderBackend parseBackend(const std::string& str);

    static std::string deviceFilter();

    static const char* backendName(LoaderBackend backend);

    static bool isVulkanUsable();

    static std::string getModuleDirectory();

  };

}

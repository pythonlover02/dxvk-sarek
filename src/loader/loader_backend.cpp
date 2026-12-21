#include <vector>

#include <vulkan/vulkan.h>

#include "loader_backend.h"

#include "../util/config/config.h"

namespace dxvk {

  LoaderBackendSelector::LoaderBackendSelector(const char* apiName, QueryProc query)
  : m_apiName(apiName), m_query(query) {

  }


  LoaderBackendSelector::~LoaderBackendSelector() {
    // Never unload, the app can still hold objects from it at exit.
  }


  void* LoaderBackendSelector::getGlProc(const char* name) {
    ensureLoaded();

    if (!m_module)
      return nullptr;

    return reinterpret_cast<void*>(::GetProcAddress(m_module, name));
  }


  void* LoaderBackendSelector::getGlProc(uint16_t ordinal) {
    ensureLoaded();

    if (!m_module)
      return nullptr;

    return reinterpret_cast<void*>(::GetProcAddress(m_module,
      MAKEINTRESOURCEA(ordinal)));
  }


  LoaderBackend LoaderBackendSelector::getBackend() {
    ensureLoaded();
    return m_backend;
  }


  void LoaderBackendSelector::ensureLoaded() {
    if (likely(m_loaded.load(std::memory_order_acquire)))
      return;

    std::lock_guard<dxvk::mutex> lock(m_mutex);

    if (!m_loaded.load(std::memory_order_relaxed)) {
      loadBackend();
      m_loaded.store(true, std::memory_order_release);
    }
  }


  void LoaderBackendSelector::loadBackend() {
    // Some APIs have to match the backend of another DLL, since
    // they pass backend objects to each other.
    LoaderBackend backend = m_query ? m_query() : LoaderBackend::Auto;
    bool forced = backend != LoaderBackend::Auto;

    if (forced) {
      Logger::info(str::format("Loader: Using ", backendName(backend), " backend to match dxgi"));
    } else {
      backend = selectBackend();
      forced = backend != LoaderBackend::Auto;

      if (forced)
        Logger::info(str::format("Loader: Using ", backendName(backend), " backend (forced)"));
    }

    if (!forced) {
      if (isVulkanUsable()) {
        Logger::info("Loader: Using Vulkan backend");
        backend = LoaderBackend::Vulkan;
      } else {
        Logger::info("Loader: No usable Vulkan device, using OpenGL backend");
        backend = LoaderBackend::OpenGL;
      }
    }

    m_backend = backend;

    if (backend != LoaderBackend::OpenGL)
      return;

    m_module = loadGlModule();

    // A forced backend does not fall back, a broken setup should be obvious.
    if (!m_module && !forced) {
      Logger::warn("Loader: Falling back to Vulkan backend");
      m_backend = LoaderBackend::Vulkan;
    }
  }


  HMODULE LoaderBackendSelector::loadGlModule() const {
    std::string path = getModuleDirectory() + m_apiName + "_gl.dll";

    HMODULE module = ::LoadLibraryA(path.c_str());

    if (!module)
      Logger::err(str::format("Loader: Failed to load ", path));

    return module;
  }


  LoaderBackend LoaderBackendSelector::selectBackend() const {
    std::string envValue = env::getEnvVar("DXVK_SAREK_BACKEND");

    if (!envValue.empty())
      return parseBackend(envValue);

    Config config = Config::getUserConfig();
    config.merge(Config::getAppConfig(env::getExePath()));

    std::string confValue = config.getOption<std::string>("dxvk.backend", "");

    if (!confValue.empty())
      return parseBackend(confValue);

    return LoaderBackend::Auto;
  }


  std::string LoaderBackendSelector::deviceFilter() {
    std::string envValue = env::getEnvVar("DXVK_FILTER_DEVICE_NAME");

    if (!envValue.empty())
      return envValue;

    Config config = Config::getUserConfig();
    config.merge(Config::getAppConfig(env::getExePath()));
    return config.getOption<std::string>("dxvk.deviceFilter", "");
  }


  LoaderBackend LoaderBackendSelector::parseBackend(const std::string& str) {
    std::string value = Config::toLower(str);

    if (value == "auto")
      return LoaderBackend::Auto;

    if (value == "vk" || value == "vulkan")
      return LoaderBackend::Vulkan;

    if (value == "gl" || value == "ogl" || value == "opengl")
      return LoaderBackend::OpenGL;

    Logger::warn(str::format("Loader: Unknown backend '", str, "', using auto"));
    return LoaderBackend::Auto;
  }


  const char* LoaderBackendSelector::backendName(LoaderBackend backend) {
    switch (backend) {
      case LoaderBackend::Auto:   return "auto";
      case LoaderBackend::Vulkan: return "Vulkan";
      case LoaderBackend::OpenGL: return "OpenGL";
    }

    return "unknown";
  }


  bool LoaderBackendSelector::isVulkanUsable() {
    HMODULE vulkan = ::LoadLibraryA("vulkan-1.dll");

    if (!vulkan) {
      Logger::info("Loader: vulkan-1.dll not found");
      return false;
    }

    auto getInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
      ::GetProcAddress(vulkan, "vkGetInstanceProcAddr"));

    if (!getInstanceProcAddr) {
      ::FreeLibrary(vulkan);
      return false;
    }

    auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(
      getInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance"));

    if (!createInstance) {
      ::FreeLibrary(vulkan);
      return false;
    }

    VkApplicationInfo appInfo = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    appInfo.pEngineName   = "DXVK";
    appInfo.apiVersion    = VK_API_VERSION_1_1;

    VkInstanceCreateInfo instanceInfo = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    instanceInfo.pApplicationInfo = &appInfo;

    VkInstance instance = VK_NULL_HANDLE;

    if (createInstance(&instanceInfo, nullptr, &instance) != VK_SUCCESS) {
      Logger::info("Loader: Failed to create Vulkan instance");
      ::FreeLibrary(vulkan);
      return false;
    }

    auto destroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(
      getInstanceProcAddr(instance, "vkDestroyInstance"));
    auto enumeratePhysicalDevices = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(
      getInstanceProcAddr(instance, "vkEnumeratePhysicalDevices"));
    auto getPhysicalDeviceProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
      getInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties"));

    bool usable = false;

    if (enumeratePhysicalDevices && getPhysicalDeviceProperties) {
      uint32_t count = 0;
      enumeratePhysicalDevices(instance, &count, nullptr);

      std::vector<VkPhysicalDevice> devices(count);

      if (count)
        enumeratePhysicalDevices(instance, &count, devices.data());

      std::string filter = deviceFilter();

      for (uint32_t i = 0; i < count; i++) {
        VkPhysicalDeviceProperties properties = { };
        getPhysicalDeviceProperties(devices[i], &properties);

        // Skip lavapipe and friends, GL on the real GPU beats them.
        if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) {
          Logger::info(str::format("Loader: Skipping CPU device ", properties.deviceName));
          continue;
        }

        if (properties.apiVersion < VK_API_VERSION_1_1)
          continue;

        if (!filter.empty() && std::string(properties.deviceName).find(filter) == std::string::npos)
          continue;

        Logger::info(str::format("Loader: Found Vulkan device ", properties.deviceName));
        usable = true;
        break;
      }
    }

    if (destroyInstance)
      destroyInstance(instance, nullptr);

    ::FreeLibrary(vulkan);
    return usable;
  }


  std::string LoaderBackendSelector::getModuleDirectory() {
    HMODULE module = nullptr;

    ::GetModuleHandleExA(
      GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
      GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
      reinterpret_cast<LPCSTR>(&LoaderBackendSelector::getModuleDirectory),
      &module);

    char path[MAX_PATH] = { };
    DWORD length = ::GetModuleFileNameA(module, path, MAX_PATH);

    std::string result(path, length);
    size_t separator = result.find_last_of("\\/");

    if (separator == std::string::npos)
      return std::string();

    return result.substr(0, separator + 1);
  }

}

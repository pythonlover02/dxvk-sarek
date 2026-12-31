#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>

#include "dxvk_options.h"
#include "dxvk_sampler.h"

#include "../util/log/log.h"
#include "../util/util_env.h"

namespace dxvk {

  namespace {

    std::optional<float> getFloatOption(const Config& config, const char* option) {
      float value = config.getOption<float>(option, NAN);

      return std::isnan(value) ? std::nullopt : std::optional<float>(value);
    }


    template<typename T, size_t N>
    std::optional<T> getNamedOption(const Config& config, const char* option, const std::pair<const char*, T> (&names)[N]) {
      std::string value = Config::toLower(config.getOption<std::string>(option, ""));

      for (const auto& entry : names) {
        if (value == entry.first)
          return entry.second;
      }

      if (!value.empty())
        Logger::warn(str::format("Unknown value for ", option, ": ", value));

      return std::nullopt;
    }


    template<typename T>
    std::optional<T> getFilterOption(const Config& config, const char* option, T nearest, T linear) {
      std::string value = Config::toLower(config.getOption<std::string>(option, ""));

      if (value == "nearest")
        return nearest;
      if (value == "linear")
        return linear;

      if (!value.empty())
        Logger::warn(str::format("Unknown value for ", option, ": ", value));

      return std::nullopt;
    }

  }


  DxvkOptions::DxvkOptions(const Config& config) {
    enableDebugUtils      = config.getOption<bool>    ("dxvk.enableDebugUtils",       false);
    enableStateCache      = config.getOption<bool>    ("dxvk.enableStateCache",       true);
    stateCachePath        = config.getOption<std::string>("dxvk.stateCachePath",      "");
    enableOpenVR          = config.getOption<bool>    ("dxvk.enableOpenVR",           true);
    numCompilerThreads    = config.getOption<int32_t> ("dxvk.numCompilerThreads",     0);
    useRawSsbo            = config.getOption<Tristate>("dxvk.useRawSsbo",             Tristate::Auto);
    shrinkNvidiaHvvHeap   = config.getOption<Tristate>("dxvk.shrinkNvidiaHvvHeap",    Tristate::Auto);
    hud                   = config.getOption<std::string>("dxvk.hud", "");
    hideIntegratedGraphics = config.getOption<bool>   ("dxvk.hideIntegratedGraphics", false);
    deviceFilter          = config.getOption<std::string>("dxvk.deviceFilter",        "");
    strictMode            = config.getOption<bool>    ("dxvk.strictMode",             false);
    shaderDumpPath        = config.getOption<std::string>("dxvk.shaderDumpPath",      "");

    // The environment variables take precedence
    if (env::getEnvVar("DXVK_SAREK_STRICT") == "1")
      strictMode = true;

    std::string dumpPath = env::getEnvVar("DXVK_SHADER_DUMP_PATH");

    if (!dumpPath.empty())
      shaderDumpPath = dumpPath;

    tilerMode             = config.getOption<Tristate>("dxvk.tilerMode",              Tristate::Auto);
    zeroMappedMemory      = config.getOption<bool>("dxvk.zeroMappedMemory", false);
    lowerSinCos           = config.getOption<Tristate>("dxvk.lowerSinCos",            Tristate::Auto);
    auto budget = config.getOption<int32_t>("dxvk.maxMemoryBudget", 0);
    maxMemoryBudget = VkDeviceSize(std::max(budget, 0)) << 20u;
    shaderCompilationMethod = config.getOption<std::string>("dxvk.shaderCompilationMethod", "dyasync");
    framePace        = config.getOption<std::string>("dxvk.framePace", "");
    lowLatencyOffset  = config.getOption<int32_t>     ("dxvk.lowLatencyOffset", 0);
    numShaderCompilerThreads = config.getOption<int32_t>("dxvk.numShaderCompilerThreads", 0);

    frameLimit = FpsLimitOptions::parse(
      config.getOption<std::string>("dxvk.frameLimitMethod", ""),
      config.getOption<std::string>("dxvk.frameCadence",     ""),
      config.getOption<std::string>("dxvk.frameLimitWait",   ""));

    magFilter   = getFilterOption(config, "dxvk.magFilter",  VK_FILTER_NEAREST, VK_FILTER_LINEAR);
    minFilter   = getFilterOption(config, "dxvk.minFilter",  VK_FILTER_NEAREST, VK_FILTER_LINEAR);
    mipmapMode  = getFilterOption(config, "dxvk.mipmapMode", VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_MIPMAP_MODE_LINEAR);
    anisotropy  = getFloatOption(config, "dxvk.anisotropy");
    lodBias     = getFloatOption(config, "dxvk.lodBias");
    minLod      = getFloatOption(config, "dxvk.minLod");
    maxLod      = getFloatOption(config, "dxvk.maxLod");
    clampNegativeLodBias = config.getOption<bool>("dxvk.clampNegativeLodBias", false);

    sampleShading   = getFloatOption(config, "dxvk.sampleShading");
    alphaToCoverage = config.getOption<bool>("dxvk.alphaToCoverage", true);
    alphaToOne      = config.getOption<bool>("dxvk.alphaToOne",      false);
    depthClamp      = config.getOption<bool>("dxvk.depthClamp",      false);

    if (sampleShading)
      sampleShading = std::clamp(*sampleShading, 0.0f, 1.0f);

    static const std::pair<const char*, VkPresentModeKHR> presentModes[] = {
      { "immediate",    VK_PRESENT_MODE_IMMEDIATE_KHR    },
      { "mailbox",      VK_PRESENT_MODE_MAILBOX_KHR      },
      { "fifo",         VK_PRESENT_MODE_FIFO_KHR         },
      { "fifo_relaxed", VK_PRESENT_MODE_FIFO_RELAXED_KHR },
    };

    static const std::pair<const char*, VkCompositeAlphaFlagBitsKHR> compositeAlphas[] = {
      { "opaque",          VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR          },
      { "pre_multiplied",  VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR  },
      { "post_multiplied", VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR },
      { "inherit",         VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR         },
    };

    presentMode     = getNamedOption(config, "dxvk.presentMode", presentModes);
    swapchainImages = std::max(config.getOption<int32_t>("dxvk.swapchainImages", 0), 0);
    compositeAlpha  = getNamedOption(config, "dxvk.compositeAlpha", compositeAlphas)
      .value_or(VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR);
    clipped         = config.getOption<bool>("dxvk.clipped", true);
    allowFse        = config.getOption<bool>("dxvk.allowFse", false);
  }


  void DxvkOptions::logUnsupported(
    const VkPhysicalDeviceFeatures& features,
    const char*                     prefix) const {
    if (sampleShading && !features.sampleRateShading)
      Logger::warn(str::format(prefix, "Sample shading is not available, ignoring dxvk.sampleShading"));

    if (alphaToOne && !features.alphaToOne)
      Logger::warn(str::format(prefix, "Alpha to one is not available, ignoring dxvk.alphaToOne"));

    if (depthClamp && !features.depthClamp)
      Logger::warn(str::format(prefix, "Depth clamp is not available, ignoring dxvk.depthClamp"));

#ifdef DXVK_BACKEND_GL
    // Swap chain details that only exist on Vulkan
    if (presentMode == VK_PRESENT_MODE_MAILBOX_KHR)
      Logger::warn("GL: Present mode mailbox is not available on OpenGL, using fifo");

    if (swapchainImages)
      Logger::warn("GL: Swap chain image count is not available on OpenGL, ignoring dxvk.swapchainImages");

    if (compositeAlpha != VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
      Logger::warn("GL: Composite alpha is not available on OpenGL, ignoring dxvk.compositeAlpha");

    if (!clipped)
      Logger::warn("GL: Clipping control is not available on OpenGL, ignoring dxvk.clipped");

    if (allowFse)
      Logger::warn("GL: Exclusive fullscreen is not available on OpenGL, ignoring dxvk.allowFse");

    if (!deviceFilter.empty() || !env::getEnvVar("DXVK_FILTER_DEVICE_NAME").empty())
      Logger::warn("GL: Device filter is not available on OpenGL, use DRI_PRIME to pick the GPU");
#endif
  }


  uint32_t DxvkOptions::overridePresentModes(
          VkPresentModeKHR*       modes,
          uint32_t                count) const {
    if (!presentMode)
      return count;

    VkPresentModeKHR mode = *presentMode;

#ifdef DXVK_BACKEND_GL
    // No mailbox on OpenGL, fifo keeps it tear free
    if (mode == VK_PRESENT_MODE_MAILBOX_KHR)
      mode = VK_PRESENT_MODE_FIFO_KHR;
#endif

    for (uint32_t i = count; i > 0; i--)
      modes[i] = modes[i - 1];

    modes[0] = mode;
    return count + 1;
  }


  void DxvkOptions::overrideSampler(
          DxvkSamplerCreateInfo&  info,
    const VkPhysicalDeviceLimits& limits,
          bool                    anisotropySupported) const {
    // Pixel coordinate samplers cannot filter or use mips freely
    bool restricted = info.usePixelCoord;

    // Forcing linear only upgrades samplers that already filter somewhere,
    // so point sampled lookup tables and pixel art stay sharp
    bool linear = info.magFilter == VK_FILTER_LINEAR
               || info.minFilter == VK_FILTER_LINEAR
               || info.mipmapMode == VK_SAMPLER_MIPMAP_MODE_LINEAR;

    if (!restricted) {
      if (magFilter && (*magFilter != VK_FILTER_LINEAR || linear))
        info.magFilter = *magFilter;

      if (minFilter && (*minFilter != VK_FILTER_LINEAR || linear))
        info.minFilter = *minFilter;

      if (mipmapMode && (*mipmapMode != VK_SAMPLER_MIPMAP_MODE_LINEAR || linear))
        info.mipmapMode = *mipmapMode;

      if (anisotropy && anisotropySupported) {
        float level = std::min(*anisotropy, limits.maxSamplerAnisotropy);

        info.useAnisotropy = level > 1.0f;
        info.maxAnisotropy = std::max(level, 1.0f);
      } else if (anisotropy) {
        static std::atomic<bool> s_warned = { false };

        if (!s_warned.exchange(true))
          Logger::warn("Anisotropic filtering is not supported, ignoring dxvk.anisotropy");
      }

      // A floor above the ceiling would be an empty range, keep the game values then
      float ceiling = maxLod.value_or(info.mipmapLodMax);

      if (minLod && *minLod <= ceiling)
        info.mipmapLodMin = *minLod;

      if (maxLod && *maxLod >= info.mipmapLodMin)
        info.mipmapLodMax = *maxLod;
    }

    if (clampNegativeLodBias)
      info.mipmapLodBias = std::max(info.mipmapLodBias, 0.0f);

    if (lodBias)
      info.mipmapLodBias = std::clamp(*lodBias, -limits.maxSamplerLodBias, limits.maxSamplerLodBias);
  }

}

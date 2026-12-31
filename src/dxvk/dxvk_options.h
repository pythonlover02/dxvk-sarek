#pragma once

#include <optional>

#include "../util/config/config.h"
#include "../util/util_fps_limiter.h"

#include "../vulkan/vulkan_loader.h"

namespace dxvk {

  struct DxvkSamplerCreateInfo;

  struct DxvkOptions {
    DxvkOptions() { }
    DxvkOptions(const Config& config);

    /// Enable debug utils (alternative to DXVK_PERF_EVENTS=1)
    bool enableDebugUtils = false;

    /// Enable state cache
    bool enableStateCache = true;

    /// Directory for the cache files, empty for the default
    std::string stateCachePath;

    /// Enable OpenVR support
    bool enableOpenVR = true;

    /// Number of compiler threads
    /// when using the state cache
    int32_t numCompilerThreads = 0;

    // Hides integrated GPUs if dedicated GPUs are
    // present. May be necessary for some games that
    // incorrectly assume monitor layouts.
    bool hideIntegratedGraphics = false;

    /// Device name
    std::string deviceFilter;

    /// Requires the optional extensions
    bool strictMode = false;

    /// Directory for shader dumps, empty to not dump
    std::string shaderDumpPath;

    // Tiler GPU tweaks. Currently biases host-visible
    // allocations toward cached memory on tilers; the
    // render-pass-op side is detected but not yet acted on.
    Tristate tilerMode = Tristate::Auto;

    // Zero-initialize host-visible mapped memory on allocation.
    // Works around games that assume freshly mapped buffers are clean.
    bool zeroMappedMemory = false;

    /// Whether to use custom sin/cos approximation
    Tristate lowerSinCos = Tristate::Auto;

    /// Memory budget in bytes
    VkDeviceSize maxMemoryBudget = 0u;

    /// Shader compilation method. Supported values:
    /// "dyasync" (default), "async", "none".
    std::string shaderCompilationMethod;

    // Number of compiler threads used by the
    // active shader compilation method
    int32_t numShaderCompilerThreads;

    /// Frame pacing mode. Supported values: "", "low-latency", "min-latency".
    /// Empty (default) preserves Sarek existing behaviour unchanged.
    std::string framePace;

    /// Fine-tuning offset for low-latency frame pacing, in microseconds.
    /// Clamped to [-10000, 10000]. Defaults to 0.
    int32_t lowLatencyOffset = 0;

    /// Shader-related options
    Tristate useRawSsbo = Tristate::Auto;

    /// Workaround for NVIDIA driver bug 3114283
    Tristate shrinkNvidiaHvvHeap;

    /// HUD elements
    std::string hud;

    /// Frame limiter method, cadence and wait
    FpsLimitOptions frameLimit;

    /// Sampler overrides, unset keeps what the game asks for
    std::optional<VkFilter>             magFilter;
    std::optional<VkFilter>             minFilter;
    std::optional<VkSamplerMipmapMode>  mipmapMode;
    std::optional<float>                anisotropy;
    std::optional<float>                lodBias;
    std::optional<float>                minLod;
    std::optional<float>                maxLod;

    /// Treat negative LOD bias from the game as zero
    bool clampNegativeLodBias = false;

    /// Minimum sample shading rate for multisampled draws, 0 turns it off
    std::optional<float> sampleShading;

    /// False turns alpha to coverage off
    bool alphaToCoverage = true;

    /// Forces alpha to one for multisampled draws
    bool alphaToOne = false;

    /// Clamps depth instead of clipping it
    bool depthClamp = false;

    /// Present mode tried before the ones the game asks for
    std::optional<VkPresentModeKHR> presentMode;

    /// Swap chain image count, 0 keeps what the game asks for
    int32_t swapchainImages = 0;

    /// Swap chain composite alpha and clipping
    VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    bool clipped = true;

    bool allowFse = false;

    /**
     * \brief Applies the sampler overrides
     *
     * Only for samplers the game creates, internal ones are left alone.
     * \param [in,out] info Sampler properties
     * \param [in] limits Device limits
     * \param [in] anisotropySupported Whether the device can filter anisotropically
     */
    void overrideSampler(
            DxvkSamplerCreateInfo&  info,
      const VkPhysicalDeviceLimits& limits,
            bool                    anisotropySupported) const;

    /**
     * \brief Logs settings the device cannot do
     *
     * \param [in] features Enabled device features
     * \param [in] prefix Log prefix of the backend
     */
    void logUnsupported(
      const VkPhysicalDeviceFeatures& features,
      const char*                     prefix) const;

    /**
     * \brief Puts the forced present mode first
     *
     * The modes of the game stay as fallbacks in case
     * the surface does not support the forced one.
     * \param [in,out] modes Present modes, room for one more
     * \param [in] count Number of present modes
     * \returns New number of present modes
     */
    uint32_t overridePresentModes(
            VkPresentModeKHR*       modes,
            uint32_t                count) const;

    /**
     * \brief Applies the swap chain image count
     *
     * \param [in] count Image count of the game
     * \returns Image count to use
     */
    uint32_t overrideImageCount(
            uint32_t                count) const {
      return swapchainImages > 0 ? uint32_t(swapchainImages) : count;
    }
  };

}

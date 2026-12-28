#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include "../dxvk/dxvk_resource.h"
#include "../dxvk/dxvk_limits.h"

#include "dxgl_format.h"
#include "dxgl_image.h"

namespace dxvk {

  class DxvkDevice;
  class DxvkCommandList;

  struct DxvkSamplerCreateInfo {
    VkFilter magFilter;
    VkFilter minFilter;
    VkSamplerMipmapMode mipmapMode;
    float               mipmapLodBias;
    float               mipmapLodMin;
    float               mipmapLodMax;
    VkBool32 useAnisotropy;
    float    maxAnisotropy;
    VkSamplerAddressMode addressModeU;
    VkSamplerAddressMode addressModeV;
    VkSamplerAddressMode addressModeW;
    VkBool32    compareToDepth;
    VkCompareOp compareOp;
    VkClearColorValue borderColor;
    VkBool32 usePixelCoord;
    VkBool32 nonSeamless;
  };


  /**
   * \brief Sampler
   */
  class DxvkSampler : public DxvkResource {

  public:

    DxvkSampler(
            DxvkDevice*             device,
      const DxvkSamplerCreateInfo&  info);

    ~DxvkSampler();

    VkSampler handle() const {
      return gl::toHandle<VkSampler>(this);
    }

    const DxvkSamplerCreateInfo& info() const {
      return m_info;
    }

    // Sampler objects override the sRGB decode setting of the texture,
    // so linear views of sRGB storage need their own object
    GLuint glSampler(bool srgbView);

    /**
     * \brief Sets the state on the bound texture, for Legacy mode
     *
     * The border color goes through the channels and the sign bias
     * of the format, like the texels it stands in for.
     */
    void applyToTexture(GLenum target, const gl::FormatInfo& format) const;

  private:

    DxvkDevice*           m_device;
    DxvkSamplerCreateInfo m_info;
    GLuint                m_samplers[2] = { };

    template<typename Fi, typename Ff, typename Ffv>
    void applyParameters(Fi seti, Ff setf, Ffv setfv) const;

  };


  enum class DxvkGpuEventStatus : uint32_t {
    Invalid   = 0,
    Pending   = 1,
    Signaled  = 2,
  };


  /**
   * \brief GPU event
   */
  class DxvkGpuEvent : public DxvkResource {

  public:

    DxvkGpuEvent();

    ~DxvkGpuEvent();

    DxvkGpuEventStatus test() const {
      return m_status.load(std::memory_order_acquire);
    }

    void reset() {
      m_status.store(DxvkGpuEventStatus::Pending, std::memory_order_release);
    }

    void signal() {
      m_status.store(DxvkGpuEventStatus::Signaled, std::memory_order_release);
    }

  private:

    std::atomic<DxvkGpuEventStatus> m_status = { DxvkGpuEventStatus::Invalid };

  };


  enum class DxvkGpuQueryStatus : uint32_t {
    Invalid   = 0,
    Pending   = 1,
    Available = 2,
    Failed    = 3,
  };

  struct DxvkQueryOcclusionData {
    uint64_t samplesPassed;
  };

  struct DxvkQueryTimestampData {
    uint64_t time;
  };

  struct DxvkQueryStatisticData {
    uint64_t iaVertices;
    uint64_t iaPrimitives;
    uint64_t vsInvocations;
    uint64_t gsInvocations;
    uint64_t gsPrimitives;
    uint64_t clipInvocations;
    uint64_t clipPrimitives;
    uint64_t fsInvocations;
    uint64_t tcsPatches;
    uint64_t tesInvocations;
    uint64_t csInvocations;
  };

  struct DxvkQueryXfbStreamData {
    uint64_t primitivesWritten;
    uint64_t primitivesNeeded;
  };

  union DxvkQueryData {
    DxvkQueryOcclusionData occlusion;
    DxvkQueryTimestampData timestamp;
    DxvkQueryStatisticData statistic;
    DxvkQueryXfbStreamData xfbStream;
  };


  /**
   * \brief GPU query
   */
  /**
   * \brief GL queries of one transform feedback run
   *
   * Primitives written and generated per vertex stream, read
   * once the GPU is done instead of right after the draw.
   */
  struct GlXfbQuerySet {
    GLuint written[MaxNumXfbStreams]   = { };
    GLuint generated[MaxNumXfbStreams] = { };
  };


  class DxvkGpuQuery : public DxvkResource {

  public:

    DxvkGpuQuery(
            DxvkDevice*         device,
            VkQueryType         type,
            VkQueryControlFlags flags,
            uint32_t            index);

    ~DxvkGpuQuery();

    VkQueryType type() const {
      return m_type;
    }

    VkQueryControlFlags flags() const {
      return m_flags;
    }

    uint32_t index() const {
      return m_index;
    }

    bool isIndexed() const {
      return false;
    }

    DxvkGpuQueryStatus getData(
            DxvkQueryData&      queryData) const;

    uint64_t begin();

    uint64_t revision() const {
      return m_beginRevision.load();
    }

    void beginGl(uint64_t revision);

    void endGl(uint64_t revision);

    void suspendGl();

    void resumeGl();

    void timestampGl(uint64_t revision);

    void addXfbGl(const std::shared_ptr<GlXfbQuerySet>& set, uint32_t stream, bool written);

    void resolveGl();

    /**
     * \brief Reads the results once the GPU has them
     *
     * Vulkan returns query results as soon as the GPU wrote them, not
     * when the command list ends, so poll for them in between.
     * \param [in] revision Revision that ended
     * \returns \c true once there is nothing left to wait for
     */
    bool tryResolveGl(uint64_t revision);

  private:

    DxvkDevice*         m_device;
    VkQueryType         m_type;
    VkQueryControlFlags m_flags;
    uint32_t            m_index;

    std::vector<GLuint> m_queries;
    uint32_t            m_active = 0;
    uint64_t            m_glRevision = 0;
    bool                m_running = false;
    struct XfbRun {
      std::shared_ptr<GlXfbQuerySet> set;
      uint32_t stream;
      bool     written;
    };

    std::vector<XfbRun> m_xfbRuns;

    uint32_t getTargets(GLenum* targets) const;

    void beginSegment();

    void endSegment();

    dxvk::mutex         m_mutex;
    uint64_t            m_pendingRevision  = 0;
    uint64_t            m_resolvedRevision = 0;
    DxvkQueryData       m_result = { };
    bool                m_failed = false;

    std::atomic<uint64_t> m_beginRevision = { 0ull };

  };


  struct DxvkFramebufferSize {
    uint32_t width;
    uint32_t height;
    uint32_t layers;
  };


  struct DxvkAttachment {
    Rc<DxvkImageView> view    = nullptr;
    VkImageLayout     layout  = VK_IMAGE_LAYOUT_UNDEFINED;
  };


  struct DxvkRenderTargets {
    DxvkAttachment depth;
    DxvkAttachment color[MaxNumRenderTargets];
  };


  struct DxvkRenderTargetLayouts {
    VkImageLayout color[MaxNumRenderTargets];
    VkImageLayout depth;
  };

}

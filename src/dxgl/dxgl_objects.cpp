#include "dxgl_device.h"
#include "dxgl_objects.h"
#include "dxgl_state.h"

namespace dxvk {

  static GLenum getGlFilter(VkFilter filter, VkSamplerMipmapMode mipmap, bool minification) {
    bool linear = filter == VK_FILTER_LINEAR;

    if (!minification)
      return linear ? GL_LINEAR : GL_NEAREST;

    if (mipmap == VK_SAMPLER_MIPMAP_MODE_LINEAR)
      return linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;

    return linear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
  }


  static GLenum getGlAddressMode(const gl::Functions& gl, VkSamplerAddressMode mode) {
    switch (mode) {
      case VK_SAMPLER_ADDRESS_MODE_REPEAT:               return GL_REPEAT;
      case VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT:      return GL_MIRRORED_REPEAT;
      case VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE:        return GL_CLAMP_TO_EDGE;
      case VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER:      return GL_CLAMP_TO_BORDER;
      case VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE: {
        if (gl.features.mirrorClampToEdge)
          return GL_MIRROR_CLAMP_TO_EDGE_EXT;

        // Same result for coordinates between -1 and 1
        static bool s_warned = false;

        if (!std::exchange(s_warned, true))
          Logger::warn("GL: Mirror clamp to edge unsupported, using mirrored repeat");

        return GL_MIRRORED_REPEAT;
      }
      default:                                           return GL_REPEAT;
    }
  }


  GLenum getGlCompareOp(VkCompareOp op) {
    switch (op) {
      case VK_COMPARE_OP_NEVER:            return GL_NEVER;
      case VK_COMPARE_OP_LESS:             return GL_LESS;
      case VK_COMPARE_OP_EQUAL:            return GL_EQUAL;
      case VK_COMPARE_OP_LESS_OR_EQUAL:    return GL_LEQUAL;
      case VK_COMPARE_OP_GREATER:          return GL_GREATER;
      case VK_COMPARE_OP_NOT_EQUAL:        return GL_NOTEQUAL;
      case VK_COMPARE_OP_GREATER_OR_EQUAL: return GL_GEQUAL;
      case VK_COMPARE_OP_ALWAYS:           return GL_ALWAYS;
      default:                             return GL_ALWAYS;
    }
  }


  DxvkSampler::DxvkSampler(
          DxvkDevice*             device,
    const DxvkSamplerCreateInfo&  info)
  : m_device(device), m_info(info) {

  }


  DxvkSampler::~DxvkSampler() {
    if (m_samplers[0] || m_samplers[1]) {
      GLuint a = m_samplers[0];
      GLuint b = m_samplers[1];

      m_device->runAsync([a, b] (GlState& state) {
        if (a) state.forgetSampler(a);
        if (b) state.forgetSampler(b);
        if (a) state.gl.glDeleteSamplers(1, &a);
        if (b) state.gl.glDeleteSamplers(1, &b);
      });
    }
  }


  template<typename Fi, typename Ff, typename Ffv>
  void DxvkSampler::applyParameters(Fi seti, Ff setf, Ffv setfv) const {
    const gl::Functions& gl = m_device->gl();

    seti(GL_TEXTURE_MAG_FILTER, getGlFilter(m_info.magFilter, m_info.mipmapMode, false));
    seti(GL_TEXTURE_MIN_FILTER, getGlFilter(m_info.minFilter, m_info.mipmapMode, true));
    seti(GL_TEXTURE_WRAP_S, getGlAddressMode(gl, m_info.addressModeU));
    seti(GL_TEXTURE_WRAP_T, getGlAddressMode(gl, m_info.addressModeV));
    seti(GL_TEXTURE_WRAP_R, getGlAddressMode(gl, m_info.addressModeW));

    setf(GL_TEXTURE_MIN_LOD, m_info.mipmapLodMin);
    setf(GL_TEXTURE_MAX_LOD, m_info.mipmapLodMax);
    setf(GL_TEXTURE_LOD_BIAS, m_info.mipmapLodBias);

    if (gl.features.anisotropicFilter) {
      float anisotropy = m_info.useAnisotropy
        ? std::min(m_info.maxAnisotropy, gl.maxAnisotropy)
        : 1.0f;
      setf(GL_TEXTURE_MAX_ANISOTROPY_EXT, anisotropy);
    }

    if (m_info.compareToDepth) {
      seti(GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
      seti(GL_TEXTURE_COMPARE_FUNC, getGlCompareOp(m_info.compareOp));
    } else {
      seti(GL_TEXTURE_COMPARE_MODE, GL_NONE);
    }

    setfv(GL_TEXTURE_BORDER_COLOR, m_info.borderColor.float32);

    if (gl.features.seamlessCubeMapPerTexture)
      seti(GL_TEXTURE_CUBE_MAP_SEAMLESS, m_info.nonSeamless ? GL_FALSE : GL_TRUE);
  }


  GLuint DxvkSampler::glSampler(bool srgbView) {
    const gl::Functions& gl = m_device->gl();

    if (!gl.features.textureSrgbDecode)
      srgbView = true;

    GLuint& sampler = m_samplers[srgbView ? 1 : 0];

    if (likely(sampler))
      return sampler;

    gl.glGenSamplers(1, &sampler);

    GLuint name = sampler;

    applyParameters(
      [&gl, name] (GLenum pname, GLint value) { gl.glSamplerParameteri(name, pname, value); },
      [&gl, name] (GLenum pname, GLfloat value) { gl.glSamplerParameterf(name, pname, value); },
      [&gl, name] (GLenum pname, const GLfloat* value) { gl.glSamplerParameterfv(name, pname, value); });

    if (!srgbView)
      gl.glSamplerParameteri(name, GL_TEXTURE_SRGB_DECODE_EXT, GL_SKIP_DECODE_EXT);

    return sampler;
  }


  void DxvkSampler::applyToTexture(GLenum target, const gl::FormatInfo& format) const {
    applyParameters(
      [target] (GLenum pname, GLint value) { ::glTexParameteri(target, pname, value); },
      [target] (GLenum pname, GLfloat value) { ::glTexParameterf(target, pname, value); },
      [target, &format] (GLenum pname, const GLfloat* value) {
        if (pname != GL_TEXTURE_BORDER_COLOR) {
          ::glTexParameterfv(target, pname, value);
          return;
        }

        // GL takes the border in the channels of the storage, which
        // the sample is read from before the swizzle and sign fixup
        float scale, bias;
        gl::signScaleBias(format, scale, bias);

        GLfloat border[4] = { value[0], value[1], value[2], value[3] };

        for (uint32_t i = 0; i < 4; i++) {
          GLint channel = format.channels[i];

          if (channel >= GL_RED && channel <= GL_ALPHA)
            border[channel - GL_RED] = (value[i] - bias) / scale;
        }

        ::glTexParameterfv(target, pname, border);
      });
  }


  DxvkGpuEvent::DxvkGpuEvent() {

  }


  DxvkGpuEvent::~DxvkGpuEvent() {

  }


  DxvkGpuQuery::DxvkGpuQuery(
          DxvkDevice*         device,
          VkQueryType         type,
          VkQueryControlFlags flags,
          uint32_t            index)
  : m_device(device), m_type(type), m_flags(flags), m_index(index) {

  }


  DxvkGpuQuery::~DxvkGpuQuery() {
    if (m_queries.empty())
      return;

    m_device->runAsync([queries = std::move(m_queries)] (GlState& state) {
      state.gl.glDeleteQueries(GLsizei(queries.size()), queries.data());
    });
  }


  DxvkGpuQueryStatus DxvkGpuQuery::getData(DxvkQueryData& queryData) const {
    std::lock_guard<dxvk::mutex> lock(const_cast<dxvk::mutex&>(m_mutex));

    uint64_t revision = m_beginRevision.load(std::memory_order_acquire);

    if (!revision)
      return DxvkGpuQueryStatus::Invalid;

    if (m_resolvedRevision != revision)
      return DxvkGpuQueryStatus::Pending;

    if (m_failed)
      return DxvkGpuQueryStatus::Failed;

    queryData = m_result;
    return DxvkGpuQueryStatus::Available;
  }


  uint64_t DxvkGpuQuery::begin() {
    return ++m_beginRevision;
  }


  uint32_t DxvkGpuQuery::getTargets(GLenum* targets) const {
    const gl::Functions& gl = m_device->gl();

    if (m_type == VK_QUERY_TYPE_OCCLUSION) {
      bool precise = gl.mode != gl::Mode::Main || (m_flags & VK_QUERY_CONTROL_PRECISE_BIT);
      targets[0] = precise ? GL_SAMPLES_PASSED : GL_ANY_SAMPLES_PASSED;
      return 1;
    }

    if (m_type != VK_QUERY_TYPE_PIPELINE_STATISTICS || !gl.features.pipelineStatistics)
      return 0;

    // Same order as DxvkQueryStatisticData, zero for stages GL lacks
    targets[0]  = GL_VERTICES_SUBMITTED_ARB;
    targets[1]  = GL_PRIMITIVES_SUBMITTED_ARB;
    targets[2]  = GL_VERTEX_SHADER_INVOCATIONS_ARB;
    targets[3]  = GL_GEOMETRY_SHADER_INVOCATIONS;
    targets[4]  = GL_GEOMETRY_SHADER_PRIMITIVES_EMITTED_ARB;
    targets[5]  = GL_CLIPPING_INPUT_PRIMITIVES_ARB;
    targets[6]  = GL_CLIPPING_OUTPUT_PRIMITIVES_ARB;
    targets[7]  = GL_FRAGMENT_SHADER_INVOCATIONS_ARB;
    targets[8]  = gl.features.tessellation ? GL_TESS_CONTROL_SHADER_PATCHES_ARB : 0;
    targets[9]  = gl.features.tessellation ? GL_TESS_EVALUATION_SHADER_INVOCATIONS_ARB : 0;
    targets[10] = gl.features.computeShader ? GL_COMPUTE_SHADER_INVOCATIONS_ARB : 0;
    return 11;
  }


  void DxvkGpuQuery::beginSegment() {
    const gl::Functions& gl = m_device->gl();

    GLenum targets[11];
    uint32_t count = getTargets(targets);

    if (!count)
      return;

    if ((m_active + 1) * count > m_queries.size()) {
      m_queries.resize((m_active + 1) * count);
      gl.glGenQueries(GLsizei(count), &m_queries[m_active * count]);
    }

    for (uint32_t i = 0; i < count; i++) {
      if (targets[i])
        gl.glBeginQuery(targets[i], m_queries[m_active * count + i]);
    }

    m_running = true;
  }


  void DxvkGpuQuery::endSegment() {
    if (!m_running)
      return;

    GLenum targets[11];
    uint32_t count = getTargets(targets);

    for (uint32_t i = 0; i < count; i++) {
      if (targets[i])
        m_device->gl().glEndQuery(targets[i]);
    }

    m_active += 1;
    m_running = false;
  }


  void DxvkGpuQuery::beginGl(uint64_t revision) {
    if (m_glRevision != revision) {
      m_glRevision = revision;
      m_active = 0;
      m_xfbRuns.clear();
    }

    beginSegment();
  }


  void DxvkGpuQuery::endGl(uint64_t revision) {
    endSegment();

    { std::lock_guard<dxvk::mutex> lock(m_mutex);
      m_pendingRevision = revision;
    }

    m_device->trackPendingQuery(this, revision);
  }


  void DxvkGpuQuery::suspendGl() {
    endSegment();
  }


  void DxvkGpuQuery::resumeGl() {
    beginSegment();
  }


  void DxvkGpuQuery::addXfbGl(const std::shared_ptr<GlXfbQuerySet>& set, uint32_t stream, bool written) {
    m_xfbRuns.push_back({ set, stream, written });
  }


  void DxvkGpuQuery::timestampGl(uint64_t revision) {
    const gl::Functions& gl = m_device->gl();

    if (m_queries.empty()) {
      GLuint query = 0;
      gl.glGenQueries(1, &query);
      m_queries.push_back(query);
    }

    m_glRevision = revision;
    m_active = 0;

    if (gl.features.timerQuery) {
      gl.glQueryCounter(m_queries[0], GL_TIMESTAMP);
      m_active = 1;
    }

    { std::lock_guard<dxvk::mutex> lock(m_mutex);
      m_pendingRevision = revision;
    }

    m_device->trackPendingQuery(this, revision);
  }


  bool DxvkGpuQuery::tryResolveGl(uint64_t revision) {
    const gl::Functions& gl = m_device->gl();

    // Begun again since, or stream output runs which only resolve
    // once their command list is done
    if (m_glRevision != revision || m_running || m_type == VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT)
      return true;

    { std::lock_guard<dxvk::mutex> lock(m_mutex);

      if (m_pendingRevision != revision || m_resolvedRevision == revision)
        return true;
    }

    GLenum targets[11];
    uint32_t count = m_type == VK_QUERY_TYPE_TIMESTAMP ? 1 : getTargets(targets);

    if (m_type == VK_QUERY_TYPE_TIMESTAMP)
      targets[0] = GL_TIMESTAMP;

    for (uint32_t s = 0; s < m_active; s++) {
      for (uint32_t i = 0; i < count; i++) {
        if (!targets[i])
          continue;

        GLuint available = GL_FALSE;
        gl.glGetQueryObjectuiv(m_queries[s * count + i], GL_QUERY_RESULT_AVAILABLE, &available);

        if (!available)
          return false;
      }
    }

    resolveGl();
    return true;
  }


  void DxvkGpuQuery::resolveGl() {
    const gl::Functions& gl = m_device->gl();

    // Read already while the command list was still running
    if (m_type != VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT) {
      std::lock_guard<dxvk::mutex> lock(m_mutex);

      if (m_resolvedRevision == m_pendingRevision)
        return;
    }

    DxvkQueryData result = { };
    bool failed = false;

    if (m_type == VK_QUERY_TYPE_TIMESTAMP) {
      if (gl.features.timerQuery && m_active) {
        GLuint64 value = 0;
        gl.glGetQueryObjectui64v(m_queries[0], GL_QUERY_RESULT, &value);
        result.timestamp.time = value;
      } else {
        failed = true;
      }
    } else if (m_type == VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT) {
      for (const auto& run : m_xfbRuns) {
        GLuint value = 0;
        gl.glGetQueryObjectuiv(run.set->generated[run.stream], GL_QUERY_RESULT, &value);
        result.xfbStream.primitivesNeeded += value;

        if (run.written) {
          gl.glGetQueryObjectuiv(run.set->written[run.stream], GL_QUERY_RESULT, &value);
          result.xfbStream.primitivesWritten += value;
        }
      }

      m_xfbRuns.clear();
    } else {
      // One set of GL queries per segment, other queries of
      // the same type can interrupt this one.
      GLenum targets[11];
      uint32_t count = getTargets(targets);
      uint64_t values[11] = { };

      for (uint32_t s = 0; s < m_active; s++) {
        for (uint32_t i = 0; i < count; i++) {
          if (!targets[i])
            continue;

          GLuint64 value = 0;
          gl.glGetQueryObjectui64v(m_queries[s * count + i], GL_QUERY_RESULT, &value);
          values[i] += value;
        }
      }

      if (m_type == VK_QUERY_TYPE_OCCLUSION) {
        result.occlusion.samplesPassed = values[0];
      } else {
        auto& s = result.statistic;
        s.iaVertices      = values[0];
        s.iaPrimitives    = values[1];
        s.vsInvocations   = values[2];
        s.gsInvocations   = values[3];
        s.gsPrimitives    = values[4];
        s.clipInvocations = values[5];
        s.clipPrimitives  = values[6];
        s.fsInvocations   = values[7];
        s.tcsPatches      = values[8];
        s.tesInvocations  = values[9];
        s.csInvocations   = values[10];
      }
    }

    std::lock_guard<dxvk::mutex> lock(m_mutex);

    if (m_pendingRevision == m_beginRevision.load()) {
      m_result = result;
      m_failed = failed;
      m_resolvedRevision = m_pendingRevision;
    }
  }

}

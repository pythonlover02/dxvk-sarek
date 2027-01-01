#include <cmath>
#include <cstring>
#include <limits>

#include "../dxvk/dxvk_spec_const.h"

#include "dxgl_bcdec.h"
#include "dxgl_device.h"
#include "dxgl_state.h"

namespace dxvk {

  GLenum getGlCompareOp(VkCompareOp op);

  namespace {

    GLenum getGlBlendFactor(VkBlendFactor factor) {
      switch (factor) {
        case VK_BLEND_FACTOR_ZERO:                     return GL_ZERO;
        case VK_BLEND_FACTOR_ONE:                      return GL_ONE;
        case VK_BLEND_FACTOR_SRC_COLOR:                return GL_SRC_COLOR;
        case VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR:      return GL_ONE_MINUS_SRC_COLOR;
        case VK_BLEND_FACTOR_DST_COLOR:                return GL_DST_COLOR;
        case VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR:      return GL_ONE_MINUS_DST_COLOR;
        case VK_BLEND_FACTOR_SRC_ALPHA:                return GL_SRC_ALPHA;
        case VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA:      return GL_ONE_MINUS_SRC_ALPHA;
        case VK_BLEND_FACTOR_DST_ALPHA:                return GL_DST_ALPHA;
        case VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA:      return GL_ONE_MINUS_DST_ALPHA;
        case VK_BLEND_FACTOR_CONSTANT_COLOR:           return GL_CONSTANT_COLOR;
        case VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR: return GL_ONE_MINUS_CONSTANT_COLOR;
        case VK_BLEND_FACTOR_CONSTANT_ALPHA:           return GL_CONSTANT_ALPHA;
        case VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA: return GL_ONE_MINUS_CONSTANT_ALPHA;
        case VK_BLEND_FACTOR_SRC_ALPHA_SATURATE:       return GL_SRC_ALPHA_SATURATE;
        case VK_BLEND_FACTOR_SRC1_COLOR:               return GL_SRC1_COLOR;
        case VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR:     return GL_ONE_MINUS_SRC1_COLOR;
        case VK_BLEND_FACTOR_SRC1_ALPHA:               return GL_SRC1_ALPHA;
        case VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA:     return GL_ONE_MINUS_SRC1_ALPHA;
        default:                                       return GL_ONE;
      }
    }

    GLenum getGlBlendOp(VkBlendOp op) {
      switch (op) {
        case VK_BLEND_OP_ADD:              return GL_FUNC_ADD;
        case VK_BLEND_OP_SUBTRACT:         return GL_FUNC_SUBTRACT;
        case VK_BLEND_OP_REVERSE_SUBTRACT: return GL_FUNC_REVERSE_SUBTRACT;
        case VK_BLEND_OP_MIN:              return GL_MIN;
        case VK_BLEND_OP_MAX:              return GL_MAX;
        default:                           return GL_FUNC_ADD;
      }
    }

    GLenum getGlStencilOp(VkStencilOp op) {
      switch (op) {
        case VK_STENCIL_OP_KEEP:                return GL_KEEP;
        case VK_STENCIL_OP_ZERO:                return GL_ZERO;
        case VK_STENCIL_OP_REPLACE:             return GL_REPLACE;
        case VK_STENCIL_OP_INCREMENT_AND_CLAMP: return GL_INCR;
        case VK_STENCIL_OP_DECREMENT_AND_CLAMP: return GL_DECR;
        case VK_STENCIL_OP_INVERT:              return GL_INVERT;
        case VK_STENCIL_OP_INCREMENT_AND_WRAP:  return GL_INCR_WRAP;
        case VK_STENCIL_OP_DECREMENT_AND_WRAP:  return GL_DECR_WRAP;
        default:                                return GL_KEEP;
      }
    }

    GLenum getGlLogicOp(VkLogicOp op) {
      switch (op) {
        case VK_LOGIC_OP_CLEAR:         return GL_CLEAR;
        case VK_LOGIC_OP_AND:           return GL_AND;
        case VK_LOGIC_OP_AND_REVERSE:   return GL_AND_REVERSE;
        case VK_LOGIC_OP_COPY:          return GL_COPY;
        case VK_LOGIC_OP_AND_INVERTED:  return GL_AND_INVERTED;
        case VK_LOGIC_OP_NO_OP:         return GL_NOOP;
        case VK_LOGIC_OP_XOR:           return GL_XOR;
        case VK_LOGIC_OP_OR:            return GL_OR;
        case VK_LOGIC_OP_NOR:           return GL_NOR;
        case VK_LOGIC_OP_EQUIVALENT:    return GL_EQUIV;
        case VK_LOGIC_OP_INVERT:        return GL_INVERT;
        case VK_LOGIC_OP_OR_REVERSE:    return GL_OR_REVERSE;
        case VK_LOGIC_OP_COPY_INVERTED: return GL_COPY_INVERTED;
        case VK_LOGIC_OP_OR_INVERTED:   return GL_OR_INVERTED;
        case VK_LOGIC_OP_NAND:          return GL_NAND;
        case VK_LOGIC_OP_SET:           return GL_SET;
        default:                        return GL_COPY;
      }
    }

    GLenum getGlTopology(VkPrimitiveTopology topology) {
      switch (topology) {
        case VK_PRIMITIVE_TOPOLOGY_POINT_LIST:     return GL_POINTS;
        case VK_PRIMITIVE_TOPOLOGY_LINE_LIST:      return GL_LINES;
        case VK_PRIMITIVE_TOPOLOGY_LINE_STRIP:     return GL_LINE_STRIP;
        case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST:  return GL_TRIANGLES;
        case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP: return GL_TRIANGLE_STRIP;
        case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN:   return GL_TRIANGLE_FAN;
        case VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY:      return GL_LINES_ADJACENCY;
        case VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY:     return GL_LINE_STRIP_ADJACENCY;
        case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY:  return GL_TRIANGLES_ADJACENCY;
        case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY: return GL_TRIANGLE_STRIP_ADJACENCY;
        case VK_PRIMITIVE_TOPOLOGY_PATCH_LIST:     return GL_PATCHES;
        default:                                   return GL_TRIANGLES;
      }
    }

    GLenum getAttachmentPoint(const DxvkFormatInfo* format) {
      if (format->aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT)
        return (format->aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT)
          ? GL_DEPTH_STENCIL_ATTACHMENT : GL_STENCIL_ATTACHMENT;

      return GL_DEPTH_ATTACHMENT;
    }

    bool isSrgbFormat(VkFormat format) {
      switch (format) {
        case VK_FORMAT_R8G8B8A8_SRGB:
        case VK_FORMAT_B8G8R8A8_SRGB:
        case VK_FORMAT_A8B8G8R8_SRGB_PACK32:
        case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
        case VK_FORMAT_BC2_SRGB_BLOCK:
        case VK_FORMAT_BC3_SRGB_BLOCK:
          return true;
        default:
          return false;
      }
    }

    const char* HudVertexShader330 =
      "#version 330\n"
      "layout(location = 0) in vec2 in_pos;\n"
      "layout(location = 1) in vec2 in_coord;\n"
      "layout(location = 2) in vec4 in_color;\n"
      "uniform vec2 scale;\n"
      "out vec2 v_coord;\n"
      "out vec4 v_color;\n"
      "void main() {\n"
      "  v_coord = in_coord;\n"
      "  v_color = in_color;\n"
      "  vec2 pos = in_pos * scale;\n"
      "  gl_Position = vec4(pos.x * 2.0 - 1.0, pos.y * 2.0 - 1.0, 0.0, 1.0);\n"
      "}\n";

    const char* HudVertexShader120 =
      "#version 120\n"
      "attribute vec2 in_pos;\n"
      "attribute vec2 in_coord;\n"
      "attribute vec4 in_color;\n"
      "uniform vec2 scale;\n"
      "varying vec2 v_coord;\n"
      "varying vec4 v_color;\n"
      "void main() {\n"
      "  v_coord = in_coord;\n"
      "  v_color = in_color;\n"
      "  vec2 pos = in_pos * scale;\n"
      "  gl_Position = vec4(pos.x * 2.0 - 1.0, pos.y * 2.0 - 1.0, 0.0, 1.0);\n"
      "}\n";

    const char* HudTextShader330 =
      "#version 330\n"
      "uniform sampler2D font;\n"
      "in vec2 v_coord;\n"
      "in vec4 v_color;\n"
      "layout(location = 0) out vec4 o_color;\n"
      "void main() {\n"
      "  float value = textureLod(font, v_coord, 0.0).r - 0.5;\n"
      "  float width = fwidth(value) * 0.5;\n"
      "  float alpha = smoothstep(-width, width, value);\n"
      "  o_color = vec4(v_color.rgb, v_color.a * alpha);\n"
      "}\n";

    const char* HudTextShader120 =
      "#version 120\n"
      "uniform sampler2D font;\n"
      "varying vec2 v_coord;\n"
      "varying vec4 v_color;\n"
      "void main() {\n"
      "  float value = texture2D(font, v_coord).r - 0.5;\n"
      "  float width = fwidth(value) * 0.5;\n"
      "  float alpha = smoothstep(-width, width, value);\n"
      "  gl_FragData[0] = vec4(v_color.rgb, v_color.a * alpha);\n"
      "}\n";

    const char* HudColorShader330 =
      "#version 330\n"
      "in vec2 v_coord;\n"
      "in vec4 v_color;\n"
      "layout(location = 0) out vec4 o_color;\n"
      "void main() {\n"
      "  o_color = v_color;\n"
      "}\n";

    const char* HudColorShader120 =
      "#version 120\n"
      "varying vec2 v_coord;\n"
      "varying vec4 v_color;\n"
      "void main() {\n"
      "  gl_FragData[0] = v_color;\n"
      "}\n";

    const char* GammaVertexShader330 =
      "#version 330\n"
      "layout(location = 0) in vec2 in_pos;\n"
      "layout(location = 1) in vec2 in_coord;\n"
      "layout(location = 2) in vec4 in_color;\n"
      "out vec2 v_coord;\n"
      "void main() {\n"
      "  v_coord = in_coord;\n"
      "  gl_Position = vec4(in_pos, 0.0, 1.0);\n"
      "}\n";

    const char* GammaVertexShader120 =
      "#version 120\n"
      "attribute vec2 in_pos;\n"
      "attribute vec2 in_coord;\n"
      "attribute vec4 in_color;\n"
      "varying vec2 v_coord;\n"
      "void main() {\n"
      "  v_coord = in_coord;\n"
      "  gl_Position = vec4(in_pos, 0.0, 1.0);\n"
      "}\n";

    const char* GammaFragmentShader330 =
      "#version 330\n"
      "uniform sampler2D src;\n"
      "uniform sampler2D gamma;\n"
      "uniform float gammaScale;\n"
      "uniform float gammaBias;\n"
      "in vec2 v_coord;\n"
      "layout(location = 0) out vec4 o_color;\n"
      "void main() {\n"
      "  vec4 color = texture(src, v_coord);\n"
      "  vec3 coord = color.rgb * gammaScale + gammaBias;\n"
      "  o_color = vec4(texture(gamma, vec2(coord.r, 0.5)).r,\n"
      "                 texture(gamma, vec2(coord.g, 0.5)).g,\n"
      "                 texture(gamma, vec2(coord.b, 0.5)).b, color.a);\n"
      "}\n";

    const char* GammaFragmentShader120 =
      "#version 120\n"
      "uniform sampler2D src;\n"
      "uniform sampler2D gamma;\n"
      "uniform float gammaScale;\n"
      "uniform float gammaBias;\n"
      "varying vec2 v_coord;\n"
      "void main() {\n"
      "  vec4 color = texture2D(src, v_coord);\n"
      "  vec3 coord = color.rgb * gammaScale + gammaBias;\n"
      "  gl_FragData[0] = vec4(texture2D(gamma, vec2(coord.r, 0.5)).r,\n"
      "                        texture2D(gamma, vec2(coord.g, 0.5)).g,\n"
      "                        texture2D(gamma, vec2(coord.b, 0.5)).b, color.a);\n"
      "}\n";

  }


  static void APIENTRY debugCallback(GLenum source, GLenum type, GLuint id, GLenum severity,
      GLsizei length, const GLchar* message, const void* user) {
    if (severity != GL_DEBUG_SEVERITY_NOTIFICATION)
      Logger::warn(str::format("GL: ", message));
  }


  GlState::GlState(DxvkDevice* device)
  : device(device), gl(device->gl()), m_programs(device) {
    createContext();
  }


  GlState::~GlState() {
    for (auto& fb : m_framebuffers)
      gl.glDeleteFramebuffers(1, &fb.second.fbo);

    if (m_readFbo)  gl.glDeleteFramebuffers(1, &m_readFbo);
    if (m_resolveScratch.texture) ::glDeleteTextures(1, &m_resolveScratch.texture);
    if (m_defaultSampler) gl.glDeleteSamplers(1, &m_defaultSampler);
    forgetTextureHandles(0, 0);
    for (const auto& entry : m_nullTextures) {
      gl.glMakeTextureHandleNonResidentARB(entry.second.second);
      ::glDeleteTextures(1, &entry.second.first);
    }
    if (m_drawFbo)  gl.glDeleteFramebuffers(1, &m_drawFbo);
    if (m_vao)      gl.glDeleteVertexArrays(1, &m_vao);
    if (m_streamBuffer) gl.glDeleteBuffers(1, &m_streamBuffer);
    for (const auto& set : m_xfbQueryPool) {
      gl.glDeleteQueries(MaxNumXfbStreams, set->written);
      gl.glDeleteQueries(MaxNumXfbStreams, set->generated);
    }
    if (m_gammaTexture) ::glDeleteTextures(1, &m_gammaTexture);

    destroyContext();
  }


  void GlState::createContext() {
    static const char* ClassName = "dxgl_context_window";

    WNDCLASSEXA wc = { };
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_OWNDC;
    wc.lpfnWndProc   = DefWindowProcA;
    wc.hInstance     = ::GetModuleHandleA(nullptr);
    wc.lpszClassName = ClassName;
    ::RegisterClassExA(&wc);

    m_window = ::CreateWindowExA(0, ClassName, "dxgl", WS_POPUP,
      0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);

    if (!m_window)
      throw DxvkError("GL: Failed to create context window");

    m_dc = ::GetDC(m_window);

    PIXELFORMATDESCRIPTOR pfd = { };
    pfd.nSize       = sizeof(pfd);
    pfd.nVersion    = 1;
    pfd.dwFlags     = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType  = PFD_TYPE_RGBA;
    pfd.cColorBits  = 32;
    pfd.cAlphaBits  = 8;
    pfd.iLayerType  = PFD_MAIN_PLANE;

    int format = ::ChoosePixelFormat(m_dc, &pfd);

    if (!format || !::SetPixelFormat(m_dc, format, &pfd))
      throw DxvkError("GL: Failed to set pixel format");

    std::string debugValue = env::getEnvVar("DXVK_SAREK_GL_DEBUG");

    bool debug = debugValue.empty()
      ? device->instance()->config().getOption<bool>("dxvk.glDebug", false)
      : debugValue == "1";

    if (gl.mode == gl::Mode::Main && gl.wglCreateContextAttribsARB) {
      // Vulkan devices run with robust buffer access, which makes out of
      // bounds buffer reads return zero and drops writes, as D3D requires.
      // GL only does that in robust contexts (ARB_robust_buffer_access_behavior).
      const char* wglExtensions = gl.wglGetExtensionsStringARB ? gl.wglGetExtensionsStringARB(m_dc) : nullptr;
      bool robust = wglExtensions && std::strstr(wglExtensions, "WGL_ARB_create_context_robustness");

      if (!robust)
        Logger::warn("GL: No robust contexts, out of bounds buffer access is undefined");

      for (uint32_t attempt = robust ? 0 : 1; attempt < 2 && !m_context; attempt++) {
        int flags = (debug ? WGL_CONTEXT_DEBUG_BIT_ARB : 0)
                  | (attempt == 0 ? WGL_CONTEXT_ROBUST_ACCESS_BIT_ARB : 0);

        const int attribs[] = {
          WGL_CONTEXT_MAJOR_VERSION_ARB, int(gl.versionMajor),
          WGL_CONTEXT_MINOR_VERSION_ARB, int(gl.versionMinor),
          WGL_CONTEXT_PROFILE_MASK_ARB,  WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
          WGL_CONTEXT_FLAGS_ARB,         flags,
          0 };

        m_context = gl.wglCreateContextAttribsARB(m_dc, nullptr, attribs);

        if (attempt == 0 && !m_context)
          Logger::warn("GL: Failed to create a robust context, out of bounds buffer access is undefined");
      }
    } else {
      // Legacy mode needs GLSL 1.20, core profiles do not take it.
      m_context = ::wglCreateContext(m_dc);
    }

    if (!m_context || !::wglMakeCurrent(m_dc, m_context))
      throw DxvkError("GL: Failed to create context");

    m_currentDc = m_dc;

    if (debug && gl.features.debugOutput) {
      ::glEnable(GL_DEBUG_OUTPUT);
      ::glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
      gl.glDebugMessageCallback(&debugCallback, nullptr);
      Logger::info("GL: Debug output enabled");
    }

    if (gl.mode == gl::Mode::Main) {
      gl.glGenVertexArrays(1, &m_vao);
      gl.glBindVertexArray(m_vao);
    }

    gl.glGenFramebuffers(1, &m_readFbo);
    gl.glGenFramebuffers(1, &m_drawFbo);

    if (gl.features.clipControl)
      gl.glClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE);

    // Until a viewport is set, flip y like a negative height viewport
    m_posFixup[2] = gl.features.clipControl ? 1.0f : -1.0f;

    // The global switch overrides the per sampler one, so only use
    // it when samplers cannot choose for themselves
    if (gl.features.seamlessCubeMap && !gl.features.seamlessCubeMapPerTexture)
      ::glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

    if (gl.features.parallelShaderCompile)
      gl.glMaxShaderCompilerThreadsKHR(0xFFFFFFFFu);

    if (gl.features.provokingVertex)
      gl.glProvokingVertex(GL_FIRST_VERTEX_CONVENTION);

    // Window y grows towards the bottom of the image in both
    // coordinate paths, and D3D point sprite t grows the same
    // way. GL 4.6 section 14.4, equation 14.9.
    if (gl.glPointParameteri)
      gl.glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_LOWER_LEFT);

    // Fixed function color clamping still exists here.
    if (gl.mode == gl::Mode::Legacy && gl.glClampColor) {
      gl.glClampColor(GL_CLAMP_VERTEX_COLOR_ARB, GL_FALSE);
      gl.glClampColor(GL_CLAMP_FRAGMENT_COLOR_ARB, GL_FALSE);
    }

    // Readbacks clamp fixed point buffers to [0, 1] by default, which
    // loses negative signed normalized values, see glClampColor
    if (gl.glClampColor)
      gl.glClampColor(GL_CLAMP_READ_COLOR, GL_FALSE);

    ::glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    ::glPixelStorei(GL_PACK_ALIGNMENT, 1);

    ::glEnable(GL_SCISSOR_TEST);
    m_applied.scissor = true;

    resetPendingState();
  }


  void GlState::destroyContext() {
    ::wglMakeCurrent(nullptr, nullptr);

    if (m_context)
      ::wglDeleteContext(m_context);

    if (m_window) {
      ::ReleaseDC(m_window, m_dc);
      ::DestroyWindow(m_window);
    }
  }


  HDC GlState::makeCurrent(HWND window) {
    if (!window)
      window = m_window;

    if (window == m_currentWindow && m_currentDc)
      return m_currentDc;

    HDC dc = window == m_window ? m_dc : ::GetDC(window);

    // A window only takes a pixel format once, so windows we make
    // current get the same one as the context window.
    if (window != m_window && !::GetPixelFormat(dc)) {
      PIXELFORMATDESCRIPTOR pfd = { };
      int format = ::GetPixelFormat(m_dc);
      ::DescribePixelFormat(m_dc, format, sizeof(pfd), &pfd);
      ::SetPixelFormat(dc, format, &pfd);
    }

    if (!::wglMakeCurrent(dc, m_context)) {
      Logger::err("GL: Failed to make context current on window");
      ::wglMakeCurrent(m_dc, m_context);
      window = m_window;
      dc = m_dc;
    }

    if (m_currentWindow && m_currentWindow != m_window && m_currentDc)
      ::ReleaseDC(m_currentWindow, m_currentDc);

    m_currentWindow = window;
    m_currentDc = dc;
    m_swapInterval = -2;
    return dc;
  }


  void GlState::setSwapInterval(int32_t interval) {
    if (m_swapInterval != interval && gl.wglSwapIntervalEXT) {
      gl.wglSwapIntervalEXT(interval);
      m_swapInterval = interval;
    }
  }


  void GlState::resetPendingState() {
    dirty.set(
      GlDirtyFlag::Framebuffer,
      GlDirtyFlag::Program,
      GlDirtyFlag::VertexInput,
      GlDirtyFlag::IndexBuffer,
      GlDirtyFlag::Viewport,
      GlDirtyFlag::Rasterizer,
      GlDirtyFlag::DepthStencil,
      GlDirtyFlag::Blend,
      GlDirtyFlag::BlendConstants,
      GlDirtyFlag::DepthBias,
      GlDirtyFlag::StencilRef,
      GlDirtyFlag::Multisample,
      GlDirtyFlag::LogicOp,
      GlDirtyFlag::PushConstants);

    m_applied.program = ~0u;
    m_applied.fbo = ~0u;
    m_applied.arrayBuffer = ~0u;
    std::memset(m_applied.textures, 0, sizeof(m_applied.textures));
    std::memset(m_applied.samplerObjects, 0xFF, sizeof(m_applied.samplerObjects));
    for (auto& range : m_applied.uniformBuffers)
      range = GlBufferRange();

    for (auto& range : m_applied.storageBuffers)
      range = GlBufferRange();
    m_program = nullptr;
  }


  void GlState::bindDrawFramebuffer(GLuint fbo) {
    if (m_applied.fbo != fbo) {
      gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
      m_applied.fbo = fbo;
    }
  }


  void GlState::attachSubresource(GLenum target, GLenum attachment, DxvkImage* image,
      uint32_t mipLevel, uint32_t layer) {
    // Anything touching the presenter image needs the swap chain blit first.
    // The blit binds its own framebuffers, put back the one being set up.
    if (unlikely(m_pendingBlit.dst != nullptr) && m_pendingBlit.dst->image().ptr() == image) {
      GLint drawFbo = 0, readFbo = 0;
      ::glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
      ::glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);

      resolvePendingBlit();

      gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(drawFbo));
      gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(readFbo));
      m_applied.fbo = GLuint(drawFbo);
    }

    GlTexture* texture = image->glTexture();

    if (texture->isRenderbuffer()) {
      gl.glFramebufferRenderbuffer(target, attachment, GL_RENDERBUFFER, texture->name());
      return;
    }

    switch (texture->target()) {
      case GL_TEXTURE_2D:
      case GL_TEXTURE_2D_MULTISAMPLE:
        gl.glFramebufferTexture2D(target, attachment, texture->target(), texture->name(), mipLevel);
        break;

      case GL_TEXTURE_CUBE_MAP:
        gl.glFramebufferTexture2D(target, attachment, GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer, texture->name(), mipLevel);
        break;

      case GL_TEXTURE_2D_ARRAY:
      case GL_TEXTURE_2D_MULTISAMPLE_ARRAY:
      case GL_TEXTURE_CUBE_MAP_ARRAY:
      case GL_TEXTURE_3D:
        gl.glFramebufferTextureLayer(target, attachment, texture->name(), mipLevel, layer);
        break;
    }
  }


  static uint32_t viewLayerCount(DxvkImageView* view) {
    const DxvkImageViewCreateInfo& info = view->info();

    // 3D images are rendered to through 2D array views of their slices
    if (view->image()->info().type == VK_IMAGE_TYPE_3D && info.type == VK_IMAGE_VIEW_TYPE_3D)
      return std::max(view->image()->info().extent.depth >> info.minLevel, 1u);

    return info.numLayers;
  }


  GLuint GlState::attachLayeredView(GLenum target, GLenum attachment, DxvkImageView* view) {
    GLuint name = view->glLayeredName(gl);
    GlTexture* texture = view->image()->glTexture();

    // Mip levels of a texture view count from the first level of the view
    GLint level = name == texture->name() ? GLint(view->info().minLevel) : 0;
    gl.glFramebufferTexture(target, attachment, name, level);
    return name;
  }


  void GlState::bindScratchFramebuffer(GLenum target, GLuint fbo) {
    gl.glBindFramebuffer(target, fbo);

    // Whatever an earlier copy left attached would shrink the
    // framebuffer to the smallest attachment (GL 4.6 section 9.4.2)
    gl.glFramebufferTexture2D(target, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    gl.glFramebufferRenderbuffer(target, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
    gl.glFramebufferRenderbuffer(target, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
  }


  GLuint GlState::attachView(GLenum target, GLenum attachment, DxvkImageView* view, uint32_t layer) {
    // Drawing and clears write in the format of the view, like Vulkan
    // does, so a view with another format needs its own texture object
    if (GLuint name = view->glFormatName(gl)) {
      // 3D views keep every slice, array views start at the first layer
      if (view->image()->glTexture()->target() == GL_TEXTURE_3D)
        layer += view->info().minLayer;

      gl.glFramebufferTextureLayer(target, attachment, name, 0, GLint(layer));
      return name;
    }

    const auto& info = view->info();
    attachSubresource(target, attachment, view->image().ptr(), info.minLevel, info.minLayer + layer);
    return view->image()->glTexture()->name();
  }


  GlFramebuffer* GlState::getFramebuffer(const GlFramebufferKey& key) {
    auto entry = m_framebuffers.find(key);

    if (entry != m_framebuffers.end())
      return &entry->second;

    GlFramebuffer fb;
    gl.glGenFramebuffers(1, &fb.fbo);
    gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb.fbo);
    m_applied.fbo = fb.fbo;

    GLenum drawBuffers[MaxNumRenderTargets];
    uint32_t drawBufferCount = 0;

    // GL wants every attachment layered or none of them, see
    // FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS. Shaders that do not
    // write the layer render to the first one either way.
    bool layered = gl.features.geometryShader && gl.glFramebufferTexture;
    bool attached = false;

    auto checkLayered = [&] (DxvkImageView* view) {
      if (!view)
        return;

      attached = true;
      layered &= viewLayerCount(view) > 1 && view->glLayeredName(gl) != 0;
    };

    for (uint32_t i = 0; i < MaxNumRenderTargets; i++)
      checkLayered(colorTargets[i]);

    checkLayered(depthTarget);
    layered &= attached;

    auto attach = [&] (GLenum attachment, DxvkImageView* view) {
      fb.textures.push_back(view->image()->glTexture()->name());

      if (layered) {
        fb.textures.push_back(attachLayeredView(GL_DRAW_FRAMEBUFFER, attachment, view));
      } else {
        if (viewLayerCount(view) > 1) {
          static bool s_warned = false;

          if (!std::exchange(s_warned, true))
            Logger::warn("GL: Cannot attach every layer of a view, only the first one is rendered to");
        }

        GLuint name = attachView(GL_DRAW_FRAMEBUFFER, attachment, view);

        if (name != fb.textures.back())
          fb.textures.push_back(name);
      }
    };

    for (uint32_t i = 0; i < MaxNumRenderTargets; i++) {
      DxvkImageView* view = colorTargets[i];
      drawBuffers[i] = GL_NONE;

      if (!view)
        continue;

      attach(GL_COLOR_ATTACHMENT0 + i, view);
      drawBuffers[i] = GL_COLOR_ATTACHMENT0 + i;
      drawBufferCount = i + 1;
      fb.colorMask |= 1u << i;

      VkExtent3D extent = view->mipLevelExtent(0);
      fb.width  = fb.width  ? std::min(fb.width,  extent.width)  : extent.width;
      fb.height = fb.height ? std::min(fb.height, extent.height) : extent.height;

      // Only sRGB attachments encode, so this may cover all of them
      fb.srgb |= isSrgbFormat(view->info().format);
    }

    if (depthTarget) {
      const DxvkFormatInfo* format = depthTarget->formatInfo();
      attach(getAttachmentPoint(format), depthTarget);
      fb.hasDepth   = format->aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT;
      fb.hasStencil = format->aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT;

      VkExtent3D extent = depthTarget->mipLevelExtent(0);
      fb.width  = fb.width  ? std::min(fb.width,  extent.width)  : extent.width;
      fb.height = fb.height ? std::min(fb.height, extent.height) : extent.height;
    }

    if (drawBufferCount) {
      gl.glDrawBuffers(GLsizei(drawBufferCount), drawBuffers);
    } else {
      GLenum none = GL_NONE;
      gl.glDrawBuffers(1, &none);
      ::glReadBuffer(GL_NONE);
    }

    // Draws with only UAVs bound rasterize without attachments, which
    // GL 4.3 allows with default framebuffer parameters (section 9.2.1)
    if (fb.textures.empty()) {
      if (!gl.glFramebufferParameteri)
        return &m_framebuffers.emplace(key, std::move(fb)).first->second;

      GLint maxWidth = 0, maxHeight = 0;
      ::glGetIntegerv(GL_MAX_FRAMEBUFFER_WIDTH, &maxWidth);
      ::glGetIntegerv(GL_MAX_FRAMEBUFFER_HEIGHT, &maxHeight);

      gl.glFramebufferParameteri(GL_DRAW_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, maxWidth);
      gl.glFramebufferParameteri(GL_DRAW_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_HEIGHT, maxHeight);
    }

    GLenum status = gl.glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);

    if (status != GL_FRAMEBUFFER_COMPLETE)
      Logger::warn(str::format("GL: Framebuffer incomplete: 0x", std::hex, status));

    return &m_framebuffers.emplace(key, std::move(fb)).first->second;
  }


  void GlState::applyFramebuffer() {
    // Framebuffers are cached, so attaching alone does not catch the
    // HUD drawing into the presenter image every frame
    if (unlikely(m_pendingBlit.dst != nullptr)) {
      DxvkImage* image = m_pendingBlit.dst->image().ptr();

      for (uint32_t i = 0; i < MaxNumRenderTargets; i++) {
        if (colorTargets[i] && colorTargets[i]->image().ptr() == image) {
          resolvePendingBlit();
          break;
        }
      }
    }

    GlFramebufferKey key;

    for (uint32_t i = 0; i < MaxNumRenderTargets; i++)
      key.colorViews[i] = colorTargets[i] ? colorTargets[i]->cookie() : 0;

    key.depthView = depthTarget ? depthTarget->cookie() : 0;

    m_framebuffer = getFramebuffer(key);
    bindDrawFramebuffer(m_framebuffer->fbo);

    // Without attachments the sample count comes from the draw
    if (m_framebuffer->textures.empty() && gl.glFramebufferParameteri) {
      GLint samples = rs.sampleCount > 1 ? GLint(rs.sampleCount) : 0;

      if (m_framebuffer->defaultSamples != samples) {
        gl.glFramebufferParameteri(GL_DRAW_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_SAMPLES, samples);
        m_framebuffer->defaultSamples = samples;
      }
    }

    if (gl.features.framebufferSrgb && m_applied.srgbWrite != m_framebuffer->srgb) {
      if (m_framebuffer->srgb)
        ::glEnable(GL_FRAMEBUFFER_SRGB);
      else
        ::glDisable(GL_FRAMEBUFFER_SRGB);

      m_applied.srgbWrite = m_framebuffer->srgb;
    }
  }


  void GlState::forgetTexture(GLuint name) {
    flushXfb();

    for (auto i = m_framebuffers.begin(); i != m_framebuffers.end(); ) {
      const auto& textures = i->second.textures;

      if (std::find(textures.begin(), textures.end(), name) != textures.end()) {
        if (m_applied.fbo == i->second.fbo)
          m_applied.fbo = ~0u;

        if (m_framebuffer == &i->second)
          m_framebuffer = nullptr;

        gl.glDeleteFramebuffers(1, &i->second.fbo);
        i = m_framebuffers.erase(i);
        dirty.set(GlDirtyFlag::Framebuffer);
      } else {
        i++;
      }
    }

    for (uint32_t i = 0; i < MaxGlBindings; i++) {
      if (m_applied.textures[i] == name)
        m_applied.textures[i] = 0;
    }

    forgetTextureHandles(~0ull << 32, uint64_t(name) << 32);
  }


  void GlState::forgetSampler(GLuint name) {
    forgetTextureHandles(0xffffffffull, name);
  }


  void GlState::forgetTextureHandles(uint64_t mask, uint64_t value) {
    if (m_textureHandles.empty())
      return;

    for (auto i = m_textureHandles.begin(); i != m_textureHandles.end(); ) {
      if ((i->first & mask) == value) {
        if (i->second)
          gl.glMakeTextureHandleNonResidentARB(i->second);

        i = m_textureHandles.erase(i);
      } else {
        i++;
      }
    }
  }


  void GlState::forgetBuffer(GLuint name) {
    flushXfb();

    for (size_t i = 0; i < m_xfbPending.size(); ) {
      if (m_xfbPending[i].counter.storage->glName() == name)
        m_xfbPending.erase(m_xfbPending.begin() + i);
      else
        i += 1;
    }
    if (m_applied.arrayBuffer == name)
      m_applied.arrayBuffer = ~0u;

    for (uint32_t i = 0; i < MaxGlBindings; i++) {
      m_applied.uniformBuffers[i] = GlBufferRange();
      m_applied.storageBuffers[i] = GlBufferRange();
    }

    dirty.set(GlDirtyFlag::VertexInput, GlDirtyFlag::IndexBuffer);
  }


  void GlState::applyProgram() {
    // The swap chain context never binds shaders.
    if (!shaders[0]) {
      m_program = &m_nullProgram;

      if (m_applied.program != 0) {
        gl.glUseProgram(0);
        m_applied.program = 0;
      }

      return;
    }

    GlProgramKey key;
    key.vs  = shaders[0];
    key.tcs = shaders[4];
    key.tes = shaders[5];
    key.gs  = shaders[3];
    key.fs  = shaders[1];

    std::memcpy(key.specConstants, specConstants[0], sizeof(key.specConstants));

    // Same stage order the program cache walks when it hands out bits
    const DxvkShader* stages[] = { key.vs, key.tcs, key.tes, key.gs, key.fs };
    computeBoundMask(stages, 5, key.boundMask);
    computeImageFormats(stages, 5, key.imageFormats);

    if (key.gs)
      key.rasterizedStream = 0;

    for (uint32_t i = 0; i < attributeCount; i++)
      key.vsInputMask |= 1u << attributes[i].location;

    uint32_t samples = uint32_t(rs.sampleCount);
    if (ms.sampleMask && colorTargets[0])
      samples = std::max(samples, uint32_t(colorTargets[0]->imageInfo().sampleCount));
    key.sampleCount = std::max(samples, 1u);

    // Render targets with a swizzle, such as A8 stored as R8, remap the
    // fragment shader outputs, like DxvkContext::updateFramebuffer
    for (uint32_t i = 0; i < MaxNumRenderTargets; i++) {
      if (!colorTargets[i])
        continue;

      VkComponentMapping mapping = util::invertComponentMapping(colorTargets[i]->info().swizzle);
      key.rtSwizzles[i] = util::getComponentIndex(mapping.r, 0) << 0
                        | util::getComponentIndex(mapping.g, 1) << 4
                        | util::getComponentIndex(mapping.b, 2) << 8
                        | util::getComponentIndex(mapping.a, 3) << 12;
    }

    // GL only applies alpha to coverage with sample buffers, Vulkan
    // and D3D also drop uncovered pixels of single sample targets
    key.alphaToCoverage = ms.enableAlphaToCoverage && framebufferSamples() == 1;

    const DxvkBlendMode& b0 = blend[0];
    key.dualSource = b0.enableBlending && gl.features.dualSourceBlend && (
      util::isDualSourceBlendFactor(b0.colorSrcFactor) || util::isDualSourceBlendFactor(b0.colorDstFactor) ||
      util::isDualSourceBlendFactor(b0.alphaSrcFactor) || util::isDualSourceBlendFactor(b0.alphaDstFactor));

    m_program = m_programs.getProgram(key);

    GLuint id = m_program->valid ? m_program->id : 0;

    if (m_applied.program != id) {
      gl.glUseProgram(id);
      m_applied.program = id;
    }
  }


  void GlState::applyLegacyClipPlanes() {
    // The shader writes gl_ClipVertex, the vector D3D9 dots with the
    // planes. Plane equations go through the inverse modelview, which
    // stays identity here, and a disabled D3D9 plane is all zero.
    uint32_t mask = 0;
    std::array<std::array<float, 4>, 8> planes = { };

    if (m_program && m_program->clipPlaneSlot != ~0u) {
      const GlBufferRange& range = buffers[m_program->clipPlaneSlot];
      const float* data = range.storage
        ? reinterpret_cast<const float*>(range.storage->mapPtr(range.offset))
        : nullptr;

      uint32_t count = std::min<uint32_t>({ m_program->clipPlaneCount,
        uint32_t(planes.size()), uint32_t(std::max(gl.maxClipPlanes, 0)) });

      if (data)
        count = std::min<uint32_t>(count, uint32_t(range.length / 16));
      else
        count = 0;

      // Only enable planes that can clip, old drivers pay for each one
      for (uint32_t i = 0; i < count; i++) {
        std::memcpy(planes[i].data(), &data[4 * i], 16);

        if (planes[i] != std::array<float, 4>())
          mask |= 1u << i;
      }
    }

    for (uint32_t i = 0; i < planes.size(); i++) {
      bool enable = mask & (1u << i);

      if (enable && (!(m_clipPlaneMask & (1u << i)) || planes[i] != m_clipPlanes[i])) {
        GLdouble equation[4] = { planes[i][0], planes[i][1], planes[i][2], planes[i][3] };
        ::glClipPlane(GL_CLIP_PLANE0 + i, equation);
        m_clipPlanes[i] = planes[i];
      }

      if (enable != bool(m_clipPlaneMask & (1u << i))) {
        if (enable)
          ::glEnable(GL_CLIP_PLANE0 + i);
        else
          ::glDisable(GL_CLIP_PLANE0 + i);
      }
    }

    m_clipPlaneMask = mask;
  }


  void GlState::applyResources() {
    GlProgram* program = m_program;

    for (const auto& binding : program->samplers) {
      GLint unit = binding.unit;

      if (unit >= GLint(MaxGlBindings))
        continue;

      gl.glActiveTexture(GL_TEXTURE0 + unit);

      if (binding.texelBuffer) {
        DxvkBufferView* view = bufferViews[binding.slot];
        const DxvkBufferSliceHandle& slice = bufferViewSlices[binding.slot];
        GLuint texture = view ? view->glTexture(slice) : 0;

        if (texture && slice.storage())
          slice.storage()->prepareRead(slice.offset, slice.length);

        ::glBindTexture(GL_TEXTURE_BUFFER, texture);
        m_applied.textures[unit] = texture;
        continue;
      }

      DxvkImageView* view = views[binding.slot];
      DxvkSampler* sampler = binding.samplerSlot < MaxNumResourceSlots ? samplers[binding.samplerSlot] : nullptr;

      if (!view) {
        GLenum target = m_applied.textureTargets[unit];
        if (target)
          ::glBindTexture(target, 0);
        m_applied.textures[unit] = 0;
        continue;
      }

      GLenum target = view->bindTexture(gl, binding.target);
      m_applied.textures[unit] = view->glName(gl, binding.target);
      m_applied.textureTargets[unit] = target;

      if (gl.mode == gl::Mode::Main) {
        // Linear views of sRGB storage turn decoding off in the sampler,
        // which is only done when the bound texture is that storage. A
        // view texture has the view format already, and Mesa corrupts its
        // heap when samplers skip decoding on linear textures.
        gl::FormatInfo viewFormat = gl::lookupFormat(gl, view->info().format);
        bool skipDecode = !viewFormat.linearFormat
          && m_applied.textures[unit] == view->image()->glTexture()->name()
          && viewFormat.internalFormat != view->image()->glTexture()->internalFormat();

        // Fetches and size queries have no sampler, do not leave a stale one.
        // Unbound samplers get the state of the dummy one of the Vulkan backend.
        GLuint object = sampler ? sampler->glSampler(!skipDecode)
          : (binding.samplerSlot < MaxNumResourceSlots ? getDefaultSampler() : 0);

        if (m_applied.samplerObjects[unit] != object) {
          gl.glBindSampler(unit, object);
          m_applied.samplerObjects[unit] = object;
        }
      } else if (sampler) {
        sampler->applyToTexture(target, gl::lookupFormat(gl, view->info().format));
      }
    }

    // Creating view textures binds them, keep that off the
    // units the program samples from
    if (!program->handles.empty()) {
      gl.glActiveTexture(GL_TEXTURE0 + handleUnit());
      m_applied.textures[handleUnit()] = 0;
    }

    for (auto& binding : program->handles) {
      DxvkImageView* view = views[binding.slot];
      DxvkSampler* sampler = binding.samplerSlot < MaxNumResourceSlots ? samplers[binding.samplerSlot] : nullptr;
      GLuint texture = view ? view->glHandleName(gl, binding.target) : 0;
      GLuint64 handle;

      if (texture) {
        // View textures have the view format, sRGB decodes as usual
        GLuint object = sampler ? sampler->glSampler(true)
          : (binding.samplerSlot < MaxNumResourceSlots ? getDefaultSampler() : 0);
        handle = getTextureHandle(texture, object, binding.target);
      } else {
        if (view) {
          static bool s_warned = false;

          if (!std::exchange(s_warned, true))
            Logger::warn("GL: No texture view for a texture handle, reading zero");
        }

        handle = getNullTextureHandle(binding.target);
      }

      if (binding.handle != handle) {
        gl.glUniformHandleui64ARB(binding.location, handle);
        binding.handle = handle;
      }
    }

    for (const auto& binding : program->images)
      bindStorageImage(binding);

    for (const auto& binding : program->storage) {
      if (binding.binding >= MaxGlBindings)
        continue;

      GlBufferRange range = buffers[binding.slot];

      // Raw and structured views come in through the view binding
      if (!range.storage && bufferViews[binding.slot]) {
        const DxvkBufferSliceHandle& slice = bufferViewSlices[binding.slot];
        range.storage = slice.storage();
        range.offset  = slice.offset;
        range.length  = slice.length;
      }

      if (!range.storage) {
        gl.glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding.binding, 0);
        m_applied.storageBuffers[binding.binding] = GlBufferRange();
        continue;
      }

      range.storage->prepareRead(range.offset, range.length);

      if (m_applied.storageBuffers[binding.binding] != range) {
        gl.glBindBufferRange(GL_SHADER_STORAGE_BUFFER, binding.binding, range.storage->glName(),
          GLintptr(range.offset), GLsizeiptr(range.length));
        m_applied.storageBuffers[binding.binding] = range;
      }
    }

    for (const auto& binding : program->levelCounts) {
      DxvkImageView* view = views[binding.slot];
      gl.glUniform1i(binding.location, view ? GLint(view->info().numLevels) : 0);
    }

    for (const auto& binding : program->sampleCounts) {
      DxvkImageView* view = views[binding.slot];

      if (view)
        gl.glUniform1i(binding.location, GLint(view->imageInfo().sampleCount));
    }

    for (const auto& binding : program->blocks) {
      if (binding.binding >= MaxGlBindings)
        continue;

      GlBufferRange range = buffers[binding.slot];

      if (!range.storage)
        continue;

      range.storage->prepareRead(range.offset, range.length);

      // std140 blocks are a whole number of vectors, while the struct
      // behind them may end early. A range shorter than the block is
      // undefined behaviour in GL (4.6 section 7.6.3), Vulkan reads
      // the tail of the slice. Slices are aligned well past 16 bytes.
      range.length = std::min(align(range.length, VkDeviceSize(16)), range.storage->end() - range.offset);

      if (m_applied.uniformBuffers[binding.binding] != range || range.storage->mode() == GlBufferStorage::Mode::Shadowed) {
        gl.glBindBufferRange(GL_UNIFORM_BUFFER, binding.binding, range.storage->glName(),
          GLintptr(range.offset), GLsizeiptr(range.length));
        m_applied.uniformBuffers[binding.binding] = range;
      }
    }

    // Uniform arrays live in the program, upload again whenever
    // the binding changed since this program last saw it.
    for (auto& binding : program->arrays) {
      const GlBufferRange& range = buffers[binding.slot];

      if (!range.storage)
        continue;

      uint64_t version = m_bufferVersions[binding.slot];

      if (binding.version == version)
        continue;

      binding.version = version;

      const void* data = range.storage->mapPtr(range.offset);

      if (!data)
        continue;

      // Structs may end in the middle of a vector, such as the D3D9
      // fixed function constants with the material power last. Pad
      // the tail instead of dropping it, without reading past the end.
      VkDeviceSize length = std::min<VkDeviceSize>(VkDeviceSize(binding.vec4Count) * 16, range.length);
      GLsizei count = GLsizei((length + 15) / 16);

      if (length % 16) {
        m_uniformScratch.resize(size_t(count) * 16);
        std::memset(m_uniformScratch.data() + length, 0, m_uniformScratch.size() - size_t(length));
        std::memcpy(m_uniformScratch.data(), data, size_t(length));
        data = m_uniformScratch.data();
      }

      if (binding.locationF >= 0)
        gl.glUniform4fv(binding.locationF, count, reinterpret_cast<const GLfloat*>(data));

      if (binding.locationI >= 0)
        gl.glUniform4iv(binding.locationI, count, reinterpret_cast<const GLint*>(data));
    }

    if (gl.mode == gl::Mode::Legacy) {
      applyLegacyClipPlanes();

      // Flat colors without EXT_gpu_shader4, see legacyFlatColor
      bool flat = m_program && m_program->flatColors;

      if (flat != m_shadeFlat) {
        ::glShadeModel(flat ? GL_FLAT : GL_SMOOTH);
        m_shadeFlat = flat;
      }
    }

    // Element offset and count of every buffer view, see DxvkBufferView::glRange,
    // and how the shader converts its texels, see texelBufferFormat
    for (const auto& binding : program->ranges) {
      DxvkBufferView* view = bufferViews[binding.slot];
      std::pair<int32_t, int32_t> range = view ? view->glRange(gl, bufferViewSlices[binding.slot]) : std::make_pair(0, 0);
      gl::TexelConversion conversion = gl::TexelConversion::None;
      GLenum texelFormat = GL_NONE;

      if (view)
        texelFormat = gl::texelBufferFormat(gl::lookupFormat(gl, view->info().format), conversion);

      // Channels the format lacks read as 0 and 1 and stay that way
      int32_t channels = 4;

      if (texelFormat == GL_R8 || texelFormat == GL_R16)
        channels = 1;
      else if (texelFormat == GL_RG8 || texelFormat == GL_RG16)
        channels = 2;

      gl.glUniform3i(binding.location, range.first, range.second, int32_t(conversion) | (channels << 4));
    }

    for (const auto& binding : program->swizzles)
      applySwizzle(binding, views[binding.slot]);

    for (const auto& binding : program->signs)
      applySign(binding, views[binding.slot]);

    for (const auto& binding : program->sizes) {
      DxvkImageView* view = views[binding.slot];

      if (!view)
        continue;

      VkExtent3D extent = view->mipLevelExtent(0);
      const GLfloat size[3] = { float(extent.width), float(extent.height), float(extent.depth) };
      gl.glUniform3fv(binding.location, 1, size);
    }
  }


  uint32_t GlState::framebufferSamples() const {
    for (uint32_t i = 0; i < MaxNumRenderTargets; i++) {
      if (colorTargets[i])
        return uint32_t(colorTargets[i]->imageInfo().sampleCount);
    }

    return depthTarget ? uint32_t(depthTarget->imageInfo().sampleCount) : 1u;
  }


  void GlState::applySign(const GlProgram::SwizzleBinding& binding, DxvkImageView* view) {
    GLfloat scale[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    GLfloat bias[4] = { };

    if (view) {
      gl::FormatInfo format = gl::lookupFormat(gl, view->info().format);
      const VkComponentMapping& mapping = view->info().swizzle;
      const VkComponentSwizzle swizzle[4] = { mapping.r, mapping.g, mapping.b, mapping.a };

      GLfloat s, b;
      gl::signScaleBias(format, s, b);

      // The driver swizzles first, constants stay as they are
      for (uint32_t i = 0; i < 4; i++) {
        GLint channel = gl::mapSwizzle(format, swizzle[i], i);

        if (channel != GL_ZERO && channel != GL_ONE) {
          scale[i] = s;
          bias[i] = b;
        }
      }
    }

    if (binding.matrixLocation >= 0)
      gl.glUniform4fv(binding.matrixLocation, 1, scale);

    if (binding.constLocation >= 0)
      gl.glUniform4fv(binding.constLocation, 1, bias);
  }


  void GlState::applySwizzle(const GlProgram::SwizzleBinding& binding, DxvkImageView* view) {
    GLfloat matrix[16] = { };
    GLfloat constant[4] = { };

    VkComponentMapping mapping = view ? view->info().swizzle : VkComponentMapping();
    const VkComponentSwizzle swizzle[4] = { mapping.r, mapping.g, mapping.b, mapping.a };

    gl::FormatInfo format;

    if (view)
      format = gl::lookupFormat(gl, view->info().format);

    GLfloat scale, bias;
    gl::signScaleBias(format, scale, bias);

    // Column major, column j holds the weights of source channel j
    for (uint32_t i = 0; i < 4; i++) {
      GLint channel = gl::mapSwizzle(format, swizzle[i], i);

      if (channel == GL_ONE) {
        constant[i] = 1.0f;
      } else if (channel != GL_ZERO) {
        uint32_t source = channel == GL_ALPHA ? 3 : uint32_t(channel - GL_RED);
        matrix[source * 4 + i] = scale;
        constant[i] = bias;
      }
    }

    if (binding.matrixLocation >= 0)
      gl.glUniformMatrix4fv(binding.matrixLocation, 1, GL_FALSE, matrix);

    if (binding.constLocation >= 0)
      gl.glUniform4fv(binding.constLocation, 1, constant);
  }


  void GlState::computeBoundMask(const DxvkShader* const* stages, uint32_t count, uint64_t* mask) {
    uint32_t bit = 0;

    for (uint32_t s = 0; s < count; s++) {
      if (!stages[s])
        continue;

      const DxvkShaderCreateInfo& info = stages[s]->info();

      for (uint32_t i = 0; i < info.resourceSlotCount && bit < 256; i++, bit++) {
        const DxvkResourceSlot& slot = info.resourceSlots[i];
        bool bound = false;

        switch (slot.type) {
          case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
          case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
            bound = buffers[slot.slot].storage != nullptr;
            break;

          case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
          case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
            bound = buffers[slot.slot].storage != nullptr || bufferViews[slot.slot] != nullptr;
            break;

          case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
          case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
            bound = bufferViews[slot.slot] != nullptr;
            break;

          case VK_DESCRIPTOR_TYPE_SAMPLER:
            bound = samplers[slot.slot] != nullptr;
            break;

          default:
            bound = views[slot.slot] != nullptr;
            break;
        }

        if (bound)
          mask[bit / 64] |= uint64_t(1) << (bit % 64);
      }
    }
  }


  void GlState::computeImageFormats(const DxvkShader* const* stages, uint32_t count, uint32_t* formats) {
    uint32_t index = 0;

    for (uint32_t s = 0; s < count; s++) {
      if (!stages[s])
        continue;

      const DxvkShaderCreateInfo& info = stages[s]->info();

      for (uint32_t i = 0; i < info.resourceSlotCount; i++) {
        const DxvkResourceSlot& slot = info.resourceSlots[i];
        bool buffer = slot.type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;

        if (!buffer && slot.type != VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
          continue;

        VkFormat format = VK_FORMAT_UNDEFINED;

        if (buffer && bufferViews[slot.slot])
          format = bufferViews[slot.slot]->info().format;
        else if (!buffer && views[slot.slot])
          format = views[slot.slot]->info().format;

        if (!format)
          continue;

        // Only reads and BGRA buffers change the shader
        GLenum unitFormat = gl::storageImageFormat(gl, format, buffer);

        if (!(slot.access & VK_ACCESS_SHADER_READ_BIT) && unitFormat != GL_BGRA)
          continue;

        if (index == MaxImageFormats) {
          static bool s_warned = false;

          if (!std::exchange(s_warned, true))
            Logger::warn("GL: Too many storage views for typed reads, reading the rest as 32-bit");
          return;
        }

        formats[index++] = (slot.slot << 16) | (unitFormat & 0xffffu);
      }
    }
  }


  void GlState::bindStorageImage(const GlProgram::ImageBinding& binding) {
    GLuint texture = 0;
    GLint level = 0;
    GLboolean layered = GL_FALSE;
    GLint layer = 0;
    VkFormat format = VK_FORMAT_UNDEFINED;

    if (binding.buffer) {
      DxvkBufferView* view = bufferViews[binding.slot];

      if (view) {
        texture = view->glTexture(bufferViewSlices[binding.slot]);
        format = view->info().format;
      }
    } else {
      DxvkImageView* view = views[binding.slot];

      if (view) {
        const DxvkImageViewCreateInfo& info = view->info();
        texture = view->image()->glTexture()->name();
        level = GLint(info.minLevel);
        format = info.format;

        // The shader declaration decides between one layer and all of them
        switch (binding.target) {
          case GL_TEXTURE_2D_ARRAY:
          case GL_TEXTURE_CUBE_MAP:
          case GL_TEXTURE_CUBE_MAP_ARRAY:
          case GL_TEXTURE_3D:
          case GL_TEXTURE_2D_MULTISAMPLE_ARRAY:
            layered = GL_TRUE;
            break;

          default:
            layer = GLint(info.minLayer);
            break;
        }

        // A texture view covers exactly the levels and layers of the
        // view, the image texture would expose every layer when layered.
        // It also has the view format: image units do not store to the
        // sRGB storage of RGBA8 images, a 3D view still has every slice.
        GLuint viewTexture = view->glName(gl, binding.target);

        if (viewTexture != texture) {
          texture = viewTexture;
          level = 0;
          layer = 0;
        }
      }
    }

    if (!texture) {
      gl.glBindImageTexture(binding.unit, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R32UI);
      return;
    }

    // BGRA buffers go through an RGBA8 unit, shaders swap the channels
    GLenum internalFormat = gl::storageImageFormat(gl, format, binding.buffer);

    if (internalFormat == GL_BGRA)
      internalFormat = GL_RGBA8;

    gl.glBindImageTexture(binding.unit, texture, level, layered, layer, GL_READ_WRITE, internalFormat);
  }


  void GlState::applyPushConstants() {
    GlProgram* program = m_program;

    if (!program->pushVec4Count)
      return;

    if (program->pushVersion == m_pushVersion)
      return;

    program->pushVersion = m_pushVersion;

    GLsizei count = GLsizei(std::min(program->pushVec4Count, uint32_t(MaxPushConstantSize / 16)));

    if (program->pushLocationF >= 0)
      gl.glUniform4fv(program->pushLocationF, count, reinterpret_cast<const GLfloat*>(pushData));

    if (program->pushLocationI >= 0)
      gl.glUniform4iv(program->pushLocationI, count, reinterpret_cast<const GLint*>(pushData));
  }


  void GlState::applyRasterizerState() {
    if (gl.mode == gl::Mode::Main) {
      GLenum mode = GL_FILL;
      if (rs.polygonMode == VK_POLYGON_MODE_LINE)  mode = GL_LINE;
      if (rs.polygonMode == VK_POLYGON_MODE_POINT) mode = GL_POINT;
      ::glPolygonMode(GL_FRONT_AND_BACK, mode);
    } else {
      GLenum mode = GL_FILL;
      if (rs.polygonMode == VK_POLYGON_MODE_LINE)  mode = GL_LINE;
      if (rs.polygonMode == VK_POLYGON_MODE_POINT) mode = GL_POINT;
      ::glPolygonMode(GL_FRONT_AND_BACK, mode);
    }

    if (rs.cullMode == VK_CULL_MODE_NONE) {
      ::glDisable(GL_CULL_FACE);
    } else {
      ::glEnable(GL_CULL_FACE);
      GLenum face = GL_FRONT_AND_BACK;
      if (rs.cullMode == VK_CULL_MODE_FRONT_BIT) face = GL_FRONT;
      if (rs.cullMode == VK_CULL_MODE_BACK_BIT)  face = GL_BACK;
      ::glCullFace(face);
    }

    // With the upper left origin the winding is the same as on Vulkan.
    // The lower left origin without clip control flips it.
    bool ccw = rs.frontFace == VK_FRONT_FACE_COUNTER_CLOCKWISE;

    if (!gl.features.clipControl)
      ccw = !ccw;

    ::glFrontFace(ccw ? GL_CCW : GL_CW);

    if (gl.features.depthClamp) {
      bool clamp = !rs.depthClipEnable || device->config().depthClamp;

      if (clamp != m_applied.depthClampEnabled) {
        if (clamp)
          ::glEnable(GL_DEPTH_CLAMP);
        else
          ::glDisable(GL_DEPTH_CLAMP);
        m_applied.depthClampEnabled = clamp;
      }
    }

    // Always on in core profiles.
    if (gl.mode == gl::Mode::Legacy) {
      ::glEnable(GL_VERTEX_PROGRAM_POINT_SIZE);
      ::glEnable(GL_POINT_SPRITE);
    } else {
      ::glEnable(GL_PROGRAM_POINT_SIZE);
    }

    dirty.set(GlDirtyFlag::DepthBias);
  }


  void GlState::applyDepthStencilState() {
    if (ds.enableDepthTest) {
      ::glEnable(GL_DEPTH_TEST);
      ::glDepthFunc(getGlCompareOp(ds.depthCompareOp));
    } else {
      ::glDisable(GL_DEPTH_TEST);
    }

    ::glDepthMask(ds.enableDepthWrite ? GL_TRUE : GL_FALSE);

    if (ds.enableStencilTest) {
      ::glEnable(GL_STENCIL_TEST);

      const VkStencilOpState* faces[2] = { &ds.stencilOpFront, &ds.stencilOpBack };
      const GLenum glFaces[2] = { GL_FRONT, GL_BACK };

      for (uint32_t i = 0; i < 2; i++) {
        const VkStencilOpState& s = *faces[i];
        gl.glStencilFuncSeparate(glFaces[i], getGlCompareOp(s.compareOp), GLint(stencilRef), s.compareMask);
        gl.glStencilOpSeparate(glFaces[i], getGlStencilOp(s.failOp), getGlStencilOp(s.depthFailOp), getGlStencilOp(s.passOp));
        gl.glStencilMaskSeparate(glFaces[i], s.writeMask);
      }
    } else {
      ::glDisable(GL_STENCIL_TEST);
      gl.glStencilMaskSeparate(GL_FRONT_AND_BACK, 0xFFu);
    }
  }


  void GlState::applyBlendState() {
    bool perTarget = gl.features.drawBuffersBlend;

    for (uint32_t i = 0; i < MaxNumRenderTargets; i++) {
      const DxvkBlendMode& b = blend[i];

      // The write mask follows the output swizzle, see the program key
      VkColorComponentFlags writeMask = m_noFragmentShader ? 0 : b.writeMask;

      if (colorTargets[i]) {
        writeMask = util::remapComponentMask(writeMask,
          util::invertComponentMapping(colorTargets[i]->info().swizzle));
      }

      GLboolean r = (writeMask & VK_COLOR_COMPONENT_R_BIT) != 0;
      GLboolean g = (writeMask & VK_COLOR_COMPONENT_G_BIT) != 0;
      GLboolean bl = (writeMask & VK_COLOR_COMPONENT_B_BIT) != 0;
      GLboolean a = (writeMask & VK_COLOR_COMPONENT_A_BIT) != 0;

      if (gl.glColorMaski)
        gl.glColorMaski(i, r, g, bl, a);
      else if (i == 0)
        ::glColorMask(r, g, bl, a);

      if (!perTarget && i > 0)
        continue;

      if (b.enableBlending) {
        if (perTarget) {
          gl.glEnablei(GL_BLEND, i);
          gl.glBlendFuncSeparatei(i,
            getGlBlendFactor(b.colorSrcFactor), getGlBlendFactor(b.colorDstFactor),
            getGlBlendFactor(b.alphaSrcFactor), getGlBlendFactor(b.alphaDstFactor));
          gl.glBlendEquationSeparatei(i, getGlBlendOp(b.colorBlendOp), getGlBlendOp(b.alphaBlendOp));
        } else {
          ::glEnable(GL_BLEND);
          gl.glBlendFuncSeparate(
            getGlBlendFactor(b.colorSrcFactor), getGlBlendFactor(b.colorDstFactor),
            getGlBlendFactor(b.alphaSrcFactor), getGlBlendFactor(b.alphaDstFactor));
          gl.glBlendEquationSeparate(getGlBlendOp(b.colorBlendOp), getGlBlendOp(b.alphaBlendOp));
        }
      } else {
        if (perTarget)
          gl.glDisablei(GL_BLEND, i);
        else
          ::glDisable(GL_BLEND);
      }
    }
  }


  void GlState::applyViewports() {
    if (!viewportCount)
      return;

    const VkViewport& vp = viewports[0];
    const VkRect2D& sc = scissors[0];

    // GL takes no negative heights. The upper left origin already gives
    // the flip of the negative heights the D3D frontends use, so the
    // vertex shader flips y for positive heights. Without clip control
    // it is the other way around.
    float x = vp.x;
    float y = vp.height < 0.0f ? vp.y + vp.height : vp.y;
    float w = vp.width;
    float h = std::abs(vp.height);

    float flip = vp.height < 0.0f ? 1.0f : -1.0f;
    m_posFixup[2] = gl.features.clipControl ? flip : -flip;

    if (gl.features.viewportArray) {
      // Float viewports, so the edges clip where Vulkan clips them
      gl.glViewportIndexedf(0, x, y, std::max(w, 1.0f), std::max(h, 1.0f));
      m_posFixup[0] = 0.0f;
      m_posFixup[1] = 0.0f;
    } else {
      // Viewports are integer, the vertex shader applies the
      // fractional part D3D9 pixel center emulation needs.
      float ox = std::floor(x);
      float oy = std::floor(y);

      ::glViewport(GLint(ox), GLint(oy), GLsizei(std::max(w, 1.0f)), GLsizei(std::max(h, 1.0f)));
      m_posFixup[0] =  2.0f * (x - ox) / std::max(w, 1.0f);
      m_posFixup[1] = -2.0f * flip * (y - oy) / std::max(h, 1.0f);
    }

    ::glDepthRange(vp.minDepth, vp.maxDepth);
    ::glScissor(sc.offset.x, sc.offset.y, GLsizei(sc.extent.width), GLsizei(sc.extent.height));
    m_posFixupVersion += 1;

    // The others only come from geometry shaders, GL takes float
    // viewports there so no fixup is needed.
    if (!gl.features.viewportArray)
      return;

    uint32_t count = std::min(viewportCount, uint32_t(std::max(gl.maxViewports, 1)));

    for (uint32_t i = 1; i < count; i++) {
      const VkViewport& v = viewports[i];
      const VkRect2D& s = scissors[i];

      float vy = v.height < 0.0f ? v.y + v.height : v.y;

      gl.glViewportIndexedf(i, v.x, vy, std::max(v.width, 1.0f), std::max(std::abs(v.height), 1.0f));
      gl.glDepthRangeIndexed(i, v.minDepth, v.maxDepth);
      gl.glScissorIndexed(i, s.offset.x, s.offset.y, GLsizei(s.extent.width), GLsizei(s.extent.height));
    }
  }


  void GlState::applyVertexInput(int32_t baseVertex, uint32_t baseInstance) {
    uint32_t enabled = 0;
    m_constantAttributes = false;

    // Buffer creation and Legacy mode uploads go through the array
    // buffer binding, do not trust what we think is bound there.
    m_applied.arrayBuffer = ~0u;

    // Same packing as the vertex shader inputs
    uint32_t inputMask = m_program->vsInputMask;
    m_appliedInputMask = inputMask;

    for (uint32_t i = 0; i < attributeCount; i++) {
      const DxvkVertexAttribute& attr = attributes[i];
      const DxvkVertexBinding* binding = nullptr;

      for (uint32_t j = 0; j < bindingCount; j++) {
        if (bindings[j].binding == attr.binding)
          binding = &bindings[j];
      }

      const GlBufferRange& vb = vertexBuffers[attr.binding];

      if (!binding || !vb.storage || attr.location >= 32 || !(inputMask & (1u << attr.location)))
        continue;

      GLuint location = gl::getAttribIndex(inputMask, attr.location);

      if (location >= uint32_t(gl.maxVertexAttribs))
        continue;

      gl::VertexFormatInfo format = gl::lookupVertexFormat(gl, attr.format);

      if (!format.size) {
        // The adapter does not report these as vertex formats, the
        // frontend should never get here
        static bool s_warned = false;

        if (!std::exchange(s_warned, true))
          Logger::err(str::format("GL: Unsupported vertex format ", attr.format));

        continue;
      }

      bool instanced = binding->inputRate == VK_VERTEX_INPUT_RATE_INSTANCE;
      uint32_t stride = vertexStrides[attr.binding];

      // A stride of zero repeats the first element for every vertex and
      // instance, where GL reads the elements tightly packed instead.
      // A divisor that never advances keeps the first element, without
      // divisors the attribute takes the value of that element.
      bool repeat = !stride;

      if (repeat && !gl.features.instancedArrays) {
        setRepeatedAttribute(location, format, vb, attr.offset);
        m_constantAttributes = true;
        continue;
      }

      GLuint buffer = vb.storage->glName();

      if (m_applied.arrayBuffer != buffer) {
        gl.glBindBuffer(GL_ARRAY_BUFFER, buffer);
        m_applied.arrayBuffer = buffer;
      }

      // No base vertex or base instance in the draw, shift the
      // attribute pointers instead. GL adds the base instance
      // after the divisor, so no division here.
      VkDeviceSize offset = vb.offset + attr.offset;

      if (instanced)
        offset += VkDeviceSize(baseInstance) * VkDeviceSize(stride);
      else
        offset += VkDeviceSize(int64_t(baseVertex) * int64_t(stride));

      const void* pointer = reinterpret_cast<const void*>(uintptr_t(offset));

      if (format.integer && gl.glVertexAttribIPointer)
        gl.glVertexAttribIPointer(location, format.size, format.type, GLsizei(stride), pointer);
      else
        gl.glVertexAttribPointer(location, format.bgra ? GL_BGRA : format.size, format.type,
          format.normalized, GLsizei(stride), pointer);

      // A fetch rate of zero repeats the data of the first instance for all
      // instances. GL divisor zero means per vertex, the largest divisor
      // never advances.
      if (gl.features.instancedArrays) {
        GLuint divisor = instanced ? (binding->fetchRate ? binding->fetchRate : ~0u) : 0u;
        gl.glVertexAttribDivisor(location, repeat ? ~0u : divisor);
      }

      enabled |= 1u << location;
    }

    uint32_t changed = enabled ^ m_applied.enabledAttribs;

    for (uint32_t i = 0; i < 32; i++) {
      if (!(changed & (1u << i)))
        continue;

      if (enabled & (1u << i))
        gl.glEnableVertexAttribArray(i);
      else
        gl.glDisableVertexAttribArray(i);
    }

    m_applied.enabledAttribs = enabled;
  }


  bool GlState::hasRepeatedAttributes() const {
    for (uint32_t i = 0; i < bindingCount; i++) {
      if (vertexBuffers[bindings[i].binding].storage && !vertexStrides[bindings[i].binding])
        return true;
    }

    return false;
  }


  void GlState::setRepeatedAttribute(
          GLuint              location,
    const gl::VertexFormatInfo& format,
    const GlBufferRange&      vb,
          VkDeviceSize        offset) {
    GLenum type = format.type;
    bool packed = type == GL_UNSIGNED_INT_2_10_10_10_REV
               || type == GL_INT_2_10_10_10_REV
               || type == GL_UNSIGNED_INT_10F_11F_11F_REV;

    uint32_t componentSize = 4;

    switch (type) {
      case GL_BYTE: case GL_UNSIGNED_BYTE: componentSize = 1; break;
      case GL_SHORT: case GL_UNSIGNED_SHORT: case GL_HALF_FLOAT: componentSize = 2; break;
      default: break;
    }

    VkDeviceSize size = packed ? 4 : VkDeviceSize(componentSize) * VkDeviceSize(format.size);

    // Past the end of the buffer the element reads as zero
    uint8_t data[16] = { };

    if (offset + size <= vb.length)
      readBuffer(vb, offset, size, data);

    // Components the format does not have read as 0, 0, 0, 1
    float f[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    int32_t n[4] = { 0, 0, 0, 1 };

    if (type == GL_UNSIGNED_INT_2_10_10_10_REV || type == GL_INT_2_10_10_10_REV) {
      uint32_t v;
      std::memcpy(&v, data, 4);

      for (uint32_t c = 0; c < 4; c++) {
        uint32_t bits = c < 3 ? 10 : 2;
        uint32_t raw = (v >> (10 * c)) & ((1u << bits) - 1u);

        if (type == GL_UNSIGNED_INT_2_10_10_10_REV) {
          f[c] = format.normalized ? float(raw) / float((1u << bits) - 1u) : float(raw);
        } else {
          int32_t value = int32_t(raw << (32 - bits)) >> (32 - bits);
          f[c] = format.normalized ? std::max(float(value) / float((1 << (bits - 1)) - 1), -1.0f) : float(value);
        }
      }
    } else if (type == GL_UNSIGNED_INT_10F_11F_11F_REV) {
      uint32_t v;
      std::memcpy(&v, data, 4);

      // Unsigned small floats, 5 bit exponent and 6 or 5 bit mantissa
      auto decode = [] (uint32_t value, uint32_t mantissaBits) {
        uint32_t e = value >> mantissaBits;
        uint32_t m = value & ((1u << mantissaBits) - 1u);

        if (!e)
          return std::ldexp(float(m), -14 - int32_t(mantissaBits));

        if (e == 31)
          return m ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();

        return std::ldexp(1.0f + float(m) / float(1u << mantissaBits), int32_t(e) - 15);
      };

      f[0] = decode(v & 0x7FFu, 6);
      f[1] = decode((v >> 11) & 0x7FFu, 6);
      f[2] = decode(v >> 22, 5);
    } else {
      for (int32_t c = 0; c < format.size; c++) {
        const uint8_t* src = data + c * componentSize;

        switch (type) {
          case GL_FLOAT: {
            float v; std::memcpy(&v, src, 4);
            f[c] = v;
          } break;

          case GL_HALF_FLOAT: {
            uint16_t v; std::memcpy(&v, src, 2);
            uint32_t e = (v >> 10) & 0x1Fu;
            uint32_t m = v & 0x3FFu;
            float r = !e ? std::ldexp(float(m), -24)
              : (e == 31 ? (m ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity())
                         : std::ldexp(1.0f + float(m) / 1024.0f, int32_t(e) - 15));
            f[c] = (v & 0x8000u) ? -r : r;
          } break;

          case GL_UNSIGNED_BYTE:
            n[c] = src[0];
            f[c] = format.normalized ? float(src[0]) / 255.0f : float(src[0]);
            break;

          case GL_BYTE:
            n[c] = int8_t(src[0]);
            f[c] = format.normalized ? std::max(float(int8_t(src[0])) / 127.0f, -1.0f) : float(int8_t(src[0]));
            break;

          case GL_UNSIGNED_SHORT: {
            uint16_t v; std::memcpy(&v, src, 2);
            n[c] = v;
            f[c] = format.normalized ? float(v) / 65535.0f : float(v);
          } break;

          case GL_SHORT: {
            int16_t v; std::memcpy(&v, src, 2);
            n[c] = v;
            f[c] = format.normalized ? std::max(float(v) / 32767.0f, -1.0f) : float(v);
          } break;

          case GL_UNSIGNED_INT: case GL_INT: {
            int32_t v; std::memcpy(&v, src, 4);
            n[c] = v;
            f[c] = type == GL_INT ? float(v) : float(uint32_t(v));
          } break;

          default:
            break;
        }
      }
    }

    if (format.bgra)
      std::swap(f[0], f[2]);

    if (format.integer) {
      bool isSigned = type == GL_BYTE || type == GL_SHORT || type == GL_INT;

      if (isSigned && gl.glVertexAttribI4i)
        gl.glVertexAttribI4i(location, n[0], n[1], n[2], n[3]);
      else if (!isSigned && gl.glVertexAttribI4ui)
        gl.glVertexAttribI4ui(location, uint32_t(n[0]), uint32_t(n[1]), uint32_t(n[2]), uint32_t(n[3]));
    } else {
      gl.glVertexAttrib4f(location, f[0], f[1], f[2], f[3]);
    }
  }


  void GlState::prepareDraw(int32_t baseVertex, uint32_t baseInstance) {
    if (dirty.test(GlDirtyFlag::Framebuffer)) {
      applyFramebuffer();
      dirty.clr(GlDirtyFlag::Framebuffer);
    } else {
      bindDrawFramebuffer(m_framebuffer ? m_framebuffer->fbo : 0);
    }

    if (dirty.test(GlDirtyFlag::Program) || !m_program) {
      applyProgram();
      dirty.clr(GlDirtyFlag::Program);
      dirty.set(GlDirtyFlag::PushConstants);
    }

    if (dirty.test(GlDirtyFlag::Viewport)) {
      applyViewports();
      dirty.clr(GlDirtyFlag::Viewport);
    }

    if (dirty.test(GlDirtyFlag::Rasterizer)) {
      applyRasterizerState();
      dirty.clr(GlDirtyFlag::Rasterizer);
    }

    if (dirty.test(GlDirtyFlag::DepthBias)) {
      if (rs.depthBiasEnable) {
        ::glEnable(GL_POLYGON_OFFSET_FILL);
        ::glEnable(GL_POLYGON_OFFSET_LINE);
        ::glEnable(GL_POLYGON_OFFSET_POINT);

        if (gl.features.polygonOffsetClamp && depthBias.depthBiasClamp != 0.0f)
          gl.glPolygonOffsetClampEXT(depthBias.depthBiasSlope, depthBias.depthBiasConstant, depthBias.depthBiasClamp);
        else
          ::glPolygonOffset(depthBias.depthBiasSlope, depthBias.depthBiasConstant);
      } else {
        ::glDisable(GL_POLYGON_OFFSET_FILL);
        ::glDisable(GL_POLYGON_OFFSET_LINE);
        ::glDisable(GL_POLYGON_OFFSET_POINT);
      }

      dirty.clr(GlDirtyFlag::DepthBias);
    }

    if (dirty.test(GlDirtyFlag::DepthStencil) || dirty.test(GlDirtyFlag::StencilRef)) {
      applyDepthStencilState();
      dirty.clr(GlDirtyFlag::DepthStencil, GlDirtyFlag::StencilRef);
    }

    // Draws without a pixel shader write no color in D3D, while GL
    // leaves the outputs undefined
    if (m_noFragmentShader != !shaders[1]) {
      m_noFragmentShader = !shaders[1];
      dirty.set(GlDirtyFlag::Blend);
    }

    if (dirty.test(GlDirtyFlag::Blend)) {
      applyBlendState();
      dirty.clr(GlDirtyFlag::Blend);
    }

    if (dirty.test(GlDirtyFlag::BlendConstants)) {
      gl.glBlendColor(blendConstants.r, blendConstants.g, blendConstants.b, blendConstants.a);
      dirty.clr(GlDirtyFlag::BlendConstants);
    }

    if (dirty.test(GlDirtyFlag::Multisample)) {
      const DxvkOptions& options = device->config();

      if (ms.enableAlphaToCoverage && options.alphaToCoverage)
        ::glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
      else
        ::glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);

      // Both only change multisampled draws
      if (options.alphaToOne)
        ::glEnable(GL_SAMPLE_ALPHA_TO_ONE);

      if (options.sampleShading && gl.features.sampleShading) {
        if (*options.sampleShading > 0.0f) {
          ::glEnable(GL_SAMPLE_SHADING);
          gl.glMinSampleShading(*options.sampleShading);
        } else {
          ::glDisable(GL_SAMPLE_SHADING);
        }
      }

      if (gl.glSampleMaski && gl.mode == gl::Mode::Main) {
        if (ms.sampleMask != 0xFFFFFFFFu) {
          ::glEnable(GL_SAMPLE_MASK);
          gl.glSampleMaski(0, ms.sampleMask);
        } else {
          ::glDisable(GL_SAMPLE_MASK);
        }
      }

      dirty.clr(GlDirtyFlag::Multisample);
    }

    if (dirty.test(GlDirtyFlag::LogicOp)) {
      if (lo.enableLogicOp) {
        ::glEnable(GL_COLOR_LOGIC_OP);
        ::glLogicOp(getGlLogicOp(lo.logicOp));
      } else {
        ::glDisable(GL_COLOR_LOGIC_OP);
      }

      dirty.clr(GlDirtyFlag::LogicOp);
    }

    if (!m_program || !m_program->valid)
      return;

    if (ia.primitiveTopology == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST && gl.features.tessellation
     && m_appliedPatchVertices != ia.patchVertexCount) {
      gl.glPatchParameteri(GL_PATCH_VERTICES, GLint(std::max(ia.patchVertexCount, 1u)));
      m_appliedPatchVertices = ia.patchVertexCount;
    }

    applyResources();

    if (dirty.test(GlDirtyFlag::PushConstants)) {
      applyPushConstants();
      dirty.clr(GlDirtyFlag::PushConstants);
    }

    if (m_program->posFixupLocation >= 0 && m_program->posFixupVersion != m_posFixupVersion) {
      gl.glUniform4fv(m_program->posFixupLocation, 1, m_posFixup);
      m_program->posFixupVersion = m_posFixupVersion;
    }

    // Attributes set from buffer data read it again, D3D lets
    // applications write the buffer without binding it again
    if (dirty.test(GlDirtyFlag::VertexInput) || baseVertex != m_appliedBaseVertex || baseInstance != m_appliedBaseInstance
     || m_program->vsInputMask != m_appliedInputMask || m_constantAttributes) {
      applyVertexInput(baseVertex, baseInstance);
      m_appliedBaseVertex = baseVertex;
      m_appliedBaseInstance = baseInstance;
      dirty.clr(GlDirtyFlag::VertexInput);
    }

    uploadShadowedVertices();
    m_vertexRange = VertexRange();
  }


  bool GlState::hasShadowedVertices() const {
    for (uint32_t i = 0; i < bindingCount; i++) {
      const GlBufferRange& vb = vertexBuffers[bindings[i].binding];

      if (vb.storage && vb.storage->mode() == GlBufferStorage::Mode::Shadowed)
        return true;
    }

    return false;
  }


  void GlState::uploadShadowedVertices() {
    // Without persistent mapping the CPU writes into a shadow copy,
    // and D3D lets applications keep writing between draws without
    // rebinding, so every draw uploads the vertices it reads
    for (uint32_t i = 0; i < bindingCount; i++) {
      const DxvkVertexBinding& binding = bindings[i];
      const GlBufferRange& vb = vertexBuffers[binding.binding];

      if (!vb.storage || vb.storage->mode() != GlBufferStorage::Mode::Shadowed)
        continue;

      bool instanced = binding.inputRate == VK_VERTEX_INPUT_RATE_INSTANCE;
      uint32_t first = instanced ? m_vertexRange.firstInstance : m_vertexRange.firstVertex;
      uint32_t count = instanced ? m_vertexRange.instanceCount : m_vertexRange.vertexCount;
      VkDeviceSize stride = vertexStrides[binding.binding];

      // A fetch rate of zero never advances
      if (instanced && count != ~0u)
        count = binding.fetchRate ? (count + binding.fetchRate - 1) / binding.fetchRate : 1u;

      VkDeviceSize offset = 0;
      VkDeviceSize length = vb.length;

      if (count != ~0u && stride) {
        offset = std::min(VkDeviceSize(first) * stride, vb.length);
        length = std::min(VkDeviceSize(count) * stride, vb.length - offset);
      }

      vb.storage->prepareRead(vb.offset + offset, length);
    }
  }


  bool GlState::checkDraw(bool indexed) {
    if (unlikely(!m_program || !m_program->valid)) {
      // The failure itself was logged when the program was built
      if (m_program && !m_program->skipWarned) {
        Logger::warn("GL: Skipping draws with a program that failed to build");
        m_program->skipWarned = true;
      }

      return false;
    }

    if (unlikely(indexed && !indexBuffer.storage)) {
      static bool s_warned = false;

      if (!std::exchange(s_warned, true))
        Logger::err("GL: Indexed draw without an index buffer");

      return false;
    }

    return true;
  }


  void GlState::draw(
          uint32_t            vertexCount,
          uint32_t            instanceCount,
          uint32_t            firstVertex,
          uint32_t            firstInstance) {
    // GL adds the base instance to instanced elements, the repeated
    // ones included, so those draws shift the pointers instead
    bool baseInstance = firstInstance && gl.features.baseInstance && !hasRepeatedAttributes();
    m_vertexRange = { firstVertex, vertexCount, firstInstance, instanceCount };
    prepareDraw(0, baseInstance ? 0 : firstInstance);

    if (!checkDraw(false))
      return;

    GLenum mode = getGlTopology(ia.primitiveTopology);
    setDrawParams(int32_t(firstVertex));

    bool xfb = beginXfb(mode);

    if (baseInstance)
      gl.glDrawArraysInstancedBaseInstance(mode, GLint(firstVertex), GLsizei(vertexCount), GLsizei(instanceCount), firstInstance);
    else if (instanceCount > 1 && gl.features.drawInstanced)
      gl.glDrawArraysInstanced(mode, GLint(firstVertex), GLsizei(vertexCount), GLsizei(instanceCount));
    else
      ::glDrawArrays(mode, GLint(firstVertex), GLsizei(vertexCount));

    if (xfb)
      endXfb();

    storageBarrier();
  }


  GLenum GlState::getXfbPrimitive(GLenum mode) const {
    // GL_POINTS is zero, so only geometry shaders set a primitive
    if (m_program->xfbPrimitive != XfbPrimitiveFromDraw)
      return m_program->xfbPrimitive;

    switch (mode) {
      case GL_POINTS:
        return GL_POINTS;

      case GL_LINES:
      case GL_LINE_STRIP:
      case GL_LINES_ADJACENCY:
      case GL_LINE_STRIP_ADJACENCY:
        return GL_LINES;

      default:
        return GL_TRIANGLES;
    }
  }


  std::shared_ptr<GlXfbQuerySet> GlState::allocXfbQueries() {
    // A set stays in use while a pending counter or a D3D query
    // still has to read it
    for (const auto& set : m_xfbQueryPool) {
      if (set.use_count() == 1)
        return set;
    }

    auto set = std::make_shared<GlXfbQuerySet>();
    gl.glGenQueries(MaxNumXfbStreams, set->written);
    gl.glGenQueries(MaxNumXfbStreams, set->generated);
    m_xfbQueryPool.push_back(set);
    return set;
  }


  void GlState::beginXfbQueries(const GlXfbQuerySet& set, bool written, bool generated) {
    bool indexed = gl.features.transformFeedback3;

    for (uint32_t i = 0; i < (indexed ? MaxNumXfbStreams : 1u); i++) {
      if (written && indexed)
        gl.glBeginQueryIndexed(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, i, set.written[i]);
      else if (written)
        gl.glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, set.written[i]);

      if (generated && indexed)
        gl.glBeginQueryIndexed(GL_PRIMITIVES_GENERATED, i, set.generated[i]);
      else if (generated)
        gl.glBeginQuery(GL_PRIMITIVES_GENERATED, set.generated[i]);
    }
  }


  void GlState::endXfbQueries(bool written, bool generated) {
    bool indexed = gl.features.transformFeedback3;

    for (uint32_t i = 0; i < (indexed ? MaxNumXfbStreams : 1u); i++) {
      if (written && indexed)
        gl.glEndQueryIndexed(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, i);
      else if (written)
        gl.glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);

      if (generated && indexed)
        gl.glEndQueryIndexed(GL_PRIMITIVES_GENERATED, i);
      else if (generated)
        gl.glEndQuery(GL_PRIMITIVES_GENERATED);
    }
  }


  void GlState::countXfbQueries(const std::shared_ptr<GlXfbQuerySet>& set, bool written, int32_t rasterized) {
    // D3D streams map to GL ones the way the translator moved them
    for (auto query : m_activeXfbQueries) {
      uint32_t stream = query->index();

      if (rasterized > 0 && stream == uint32_t(rasterized))
        stream = 0;
      else if (rasterized > 0 && !stream)
        stream = uint32_t(rasterized);

      if (stream < (gl.features.transformFeedback3 ? MaxNumXfbStreams : 1u))
        query->addXfbGl(set, stream, written);
    }
  }


  uint32_t GlState::getXfbCounter(const GlBufferRange& counter) {
    // A pending count has to come from the GPU now, which waits
    for (auto p = m_xfbPending.begin(); p != m_xfbPending.end(); p++) {
      if (p->counter != counter)
        continue;

      GLuint primitives = 0;
      gl.glGetQueryObjectuiv(p->queries->written[p->stream], GL_QUERY_RESULT, &primitives);

      uint64_t bytes = uint64_t(primitives) * p->vertices * p->stride;
      uint32_t value = uint32_t(std::min<uint64_t>(p->offset + bytes, p->length));

      m_xfbPending.erase(p);

      GlBufferRange range = counter;
      range.length = sizeof(value);
      updateBuffer(range, &value);
      return value;
    }

    uint32_t value = 0;
    readBuffer(counter, 0, sizeof(value), &value);
    return value;
  }


  void GlState::resolveXfbCounters(const GlBufferRange& range) {
    for (size_t i = 0; i < m_xfbPending.size(); ) {
      if (m_xfbPending[i].counter.storage == range.storage
       && m_xfbPending[i].counter.offset < range.offset + range.length
       && range.offset < m_xfbPending[i].counter.offset + m_xfbPending[i].counter.length)
        getXfbCounter(m_xfbPending[i].counter);
      else
        i += 1;
    }
  }


  void GlState::discardXfbCounters(const GlBufferRange& range) {
    for (size_t i = 0; i < m_xfbPending.size(); ) {
      if (m_xfbPending[i].counter.storage == range.storage
       && m_xfbPending[i].counter.offset < range.offset + range.length
       && range.offset < m_xfbPending[i].counter.offset + m_xfbPending[i].counter.length)
        m_xfbPending.erase(m_xfbPending.begin() + i);
      else
        i += 1;
    }
  }


  bool GlState::beginXfb(GLenum mode) {
    // Other draws leave paused transform feedback alone, GL does not
    // capture anything while it is paused (GL 4.6 section 13.2.2)
    if (!m_program || !m_program->hasXfb || !gl.features.transformFeedback)
      return false;

    GLenum primitive = getXfbPrimitive(mode);

    // Draws that keep writing to the same buffers continue the paused
    // transform feedback, GL keeps the offsets and nothing waits
    bool resume = m_xfb.active
      && m_xfb.program == m_program
      && m_xfb.primitive == primitive
      && m_xfb.queries == m_activeXfbQueries;

    for (uint32_t i = 0; i < MaxNumXfbBuffers && resume; i++)
      resume = m_xfb.buffers[i] == xfbBuffers[i] && m_xfb.counters[i] == xfbCounters[i];

    if (m_program->rasterizerDiscard)
      ::glEnable(GL_RASTERIZER_DISCARD);

    if (resume) {
      gl.glResumeTransformFeedback();
      return true;
    }

    flushXfb();

    bool bound = false;
    bool counting = !m_activeXfbQueries.empty();

    for (uint32_t i = 0; i < MaxNumXfbBuffers; i++) {
      const GlBufferRange& buffer = xfbBuffers[i];
      m_xfb.offsets[i] = 0;

      if (!buffer.storage)
        continue;

      // The counter holds the byte offset to append at
      if (xfbCounters[i].storage)
        m_xfb.offsets[i] = getXfbCounter(xfbCounters[i]);

      VkDeviceSize offset = std::min<VkDeviceSize>(m_xfb.offsets[i], buffer.length) & ~VkDeviceSize(3);
      m_xfb.offsets[i] = uint32_t(offset);

      if (offset >= buffer.length)
        continue;

      gl.glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, i, buffer.storage->glName(),
        GLintptr(buffer.offset + offset), GLsizeiptr(buffer.length - offset));
      bound = true;
    }

    // Without buffers nothing is written, but D3D still counts the
    // primitives that needed storage and drops the rasterized ones
    m_xfb.bound = bound;
    m_xfb.counting = counting;
    m_xfb.set = bound || counting ? allocXfbQueries() : nullptr;

    if (m_xfb.set)
      beginXfbQueries(*m_xfb.set, bound, counting);

    if (bound) {
      gl.glBeginTransformFeedback(primitive);

      m_xfb.active    = true;
      m_xfb.program   = m_program;
      m_xfb.primitive = primitive;
      m_xfb.queries   = m_activeXfbQueries;

      for (uint32_t i = 0; i < MaxNumXfbBuffers; i++) {
        m_xfb.buffers[i] = xfbBuffers[i];
        m_xfb.counters[i] = xfbCounters[i];
      }
    }

    return true;
  }


  void GlState::endXfb() {
    if (m_program->rasterizerDiscard)
      ::glDisable(GL_RASTERIZER_DISCARD);

    if (!m_xfb.bound) {
      if (m_xfb.counting) {
        endXfbQueries(false, true);
        countXfbQueries(m_xfb.set, false, m_program->xfbRasterizedStream);
      }

      m_xfb.set = nullptr;
      return;
    }

    if (gl.features.transformFeedback2)
      gl.glPauseTransformFeedback();
    else
      flushXfb();
  }


  void GlState::flushXfb() {
    if (!m_xfb.active)
      return;

    gl.glEndTransformFeedback();
    endXfbQueries(true, m_xfb.counting);

    GlProgram* program = m_xfb.program;

    if (m_xfb.counting)
      countXfbQueries(m_xfb.set, true, program->xfbRasterizedStream);

    // The new append offsets stay with the queries until something
    // needs them, rather than waiting for the GPU after every draw
    uint32_t vertices = m_xfb.primitive == GL_POINTS ? 1 : (m_xfb.primitive == GL_LINES ? 2 : 3);

    for (uint32_t i = 0; i < MaxNumXfbBuffers; i++) {
      if (!m_xfb.buffers[i].storage || !m_xfb.counters[i].storage)
        continue;

      discardXfbCounters(m_xfb.counters[i]);

      GlXfbPending pending;
      pending.counter  = m_xfb.counters[i];
      pending.offset   = m_xfb.offsets[i];
      pending.stride   = program->xfbStrides[i];
      pending.vertices = vertices;
      pending.stream   = gl.features.transformFeedback3 ? program->xfbBufferStreams[i] : 0u;
      pending.length   = uint32_t(std::min<VkDeviceSize>(m_xfb.buffers[i].length, ~0u));
      pending.queries  = m_xfb.set;
      m_xfbPending.push_back(std::move(pending));
    }

    m_xfb = XfbSession();
  }


  void GlState::setDrawParams(int32_t baseVertex, bool builtin) {
    if (m_program->drawParamsLocation < 0
     || (m_program->drawParamsBase == baseVertex && m_program->drawParamsBuiltin == builtin))
      return;

    const GLint params[4] = { baseVertex, builtin ? 1 : 0, 0, 0 };
    gl.glUniform4iv(m_program->drawParamsLocation, 1, params);
    m_program->drawParamsBase = baseVertex;
    m_program->drawParamsBuiltin = builtin;
  }


  void GlState::storageBarrier() {
    // D3D makes UAV writes visible to everything that comes after
    if (m_program && (!m_program->images.empty() || !m_program->storage.empty()))
      gl.glMemoryBarrier(GL_ALL_BARRIER_BITS);
  }


  GlState::VertexRange GlState::indexedVertexRange(
          uint32_t            indexCount,
          uint32_t            firstIndex,
          int32_t             vertexOffset) const {
    VertexRange range;

    if (!indexBuffer.storage || !hasShadowedVertices())
      return range;

    // Only shadowed vertex data needs the range, and its index data
    // is on the CPU as well in that case
    auto data = reinterpret_cast<const char*>(indexBuffer.storage->mapPtr(indexBuffer.offset));
    uint32_t indexSize = indexType == VK_INDEX_TYPE_UINT16 ? 2 : 4;

    if (!data || !indexCount || VkDeviceSize(firstIndex + indexCount) * indexSize > indexBuffer.length)
      return range;

    uint32_t restart = indexSize == 2 ? 0xFFFFu : ~0u;
    uint32_t minIndex = ~0u;
    uint32_t maxIndex = 0;

    for (uint32_t i = 0; i < indexCount; i++) {
      uint32_t index;

      if (indexSize == 2) {
        uint16_t v;
        std::memcpy(&v, data + (firstIndex + i) * 2, 2);
        index = v;
      } else {
        std::memcpy(&index, data + (firstIndex + i) * 4, 4);
      }

      if (index == restart && ia.primitiveRestart)
        continue;

      minIndex = std::min(minIndex, index);
      maxIndex = std::max(maxIndex, index);
    }

    if (minIndex > maxIndex)
      return range;

    int64_t first = int64_t(minIndex) + vertexOffset;

    if (first < 0)
      return range;

    range.firstVertex = uint32_t(first);
    range.vertexCount = maxIndex - minIndex + 1;
    return range;
  }


  void GlState::drawIndexed(
          uint32_t            indexCount,
          uint32_t            instanceCount,
          uint32_t            firstIndex,
          int32_t             vertexOffset,
          uint32_t            firstInstance) {
    bool useBaseVertex = gl.features.baseVertex && vertexOffset != 0;
    bool baseInstance = firstInstance && gl.features.baseInstance && !hasRepeatedAttributes();
    m_vertexRange = indexedVertexRange(indexCount, firstIndex, vertexOffset);
    m_vertexRange.firstInstance = firstInstance;
    m_vertexRange.instanceCount = instanceCount;
    prepareDraw(useBaseVertex || baseInstance ? 0 : vertexOffset, baseInstance ? 0 : firstInstance);

    if (!checkDraw(true))
      return;

    bindIndexBuffer();

    uint32_t indexSize = indexType == VK_INDEX_TYPE_UINT16 ? 2 : 4;
    GLenum glType = indexType == VK_INDEX_TYPE_UINT16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;

    indexBuffer.storage->prepareRead(indexBuffer.offset + firstIndex * indexSize, indexCount * indexSize);

    const void* offset = reinterpret_cast<const void*>(uintptr_t(indexBuffer.offset + firstIndex * indexSize));
    GLenum mode = getGlTopology(ia.primitiveTopology);

    // gl_VertexID only includes the base vertex if GL applies it
    setDrawParams(useBaseVertex ? vertexOffset : 0);

    bool xfb = beginXfb(mode);

    if (baseInstance) {
      // Comes with GL 4.2, base vertex is core since 3.2
      gl.glDrawElementsInstancedBaseVertexBaseInstance(mode, GLsizei(indexCount), glType, offset,
        GLsizei(instanceCount), vertexOffset, firstInstance);
    } else if (instanceCount > 1 && gl.features.drawInstanced) {
      if (useBaseVertex)
        gl.glDrawElementsInstancedBaseVertex(mode, GLsizei(indexCount), glType, offset, GLsizei(instanceCount), vertexOffset);
      else
        gl.glDrawElementsInstanced(mode, GLsizei(indexCount), glType, offset, GLsizei(instanceCount));
    } else {
      if (useBaseVertex)
        gl.glDrawElementsBaseVertex(mode, GLsizei(indexCount), glType, offset, vertexOffset);
      else
        ::glDrawElements(mode, GLsizei(indexCount), glType, offset);
    }

    if (xfb)
      endXfb();

    storageBarrier();
  }


  void GlState::bindIndexBuffer() {
    if (dirty.test(GlDirtyFlag::IndexBuffer) || m_appliedIndexBuffer != indexBuffer.storage) {
      gl.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer.storage->glName());
      m_appliedIndexBuffer = indexBuffer.storage;
      dirty.clr(GlDirtyFlag::IndexBuffer);
    }

    // Vulkan restarts at the largest value of the index type, which
    // GL 4.3 calls the fixed index, older versions take it explicitly
    uint32_t restartIndex = ia.primitiveRestart && gl.mode == gl::Mode::Main
      ? (indexType == VK_INDEX_TYPE_UINT16 ? 0xFFFFu : 0xFFFFFFFFu) : 0u;

    if (m_appliedRestartIndex != restartIndex) {
      bool fixed = gl.hasVersion(4, 3) || gl.hasExtension("GL_ARB_ES3_compatibility");
      GLenum cap = fixed ? GL_PRIMITIVE_RESTART_FIXED_INDEX : GL_PRIMITIVE_RESTART;

      if (restartIndex) {
        if (!fixed)
          gl.glPrimitiveRestartIndex(restartIndex);
        ::glEnable(cap);
      } else {
        ::glDisable(cap);
      }

      m_appliedRestartIndex = restartIndex;
    }
  }


  void GlState::readBuffer(const GlBufferRange& range, VkDeviceSize offset, VkDeviceSize size, void* dst) {
    flushXfb();
    resolveXfbCounters(range);

    if (range.storage->mode() == GlBufferStorage::Mode::SystemMemory) {
      std::memcpy(dst, range.storage->mapPtr(range.offset + offset), size_t(size));
      return;
    }

    if (gl.features.imageLoadStore)
      gl.glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);

    GLenum target = GlBufferStorage::transferTarget(gl);
    gl.glBindBuffer(target, range.storage->glName());
    gl.glGetBufferSubData(target, GLintptr(range.offset + offset), GLsizeiptr(size), dst);
  }


  void GlState::drawIndirect(
          bool                indexed,
          VkDeviceSize        offset,
          uint32_t            count,
          uint32_t            stride,
    const GlBufferRange*      countBuffer,
          VkDeviceSize        countOffset) {
    if (!argBuffer.storage || (countBuffer && !countBuffer->storage))
      return;

    if (indexed && !indexBuffer.storage) {
      checkDraw(true);
      return;
    }

    uint32_t argSize = indexed ? 5 * sizeof(uint32_t) : 4 * sizeof(uint32_t);
    stride = stride ? stride : argSize;

    // Need the program to know whether the shader reads the base vertex
    prepareDraw(0, 0);

    // The first vertex of non-indexed draws only reaches the shader
    // through the uniform, and indexed draws need shader draw parameters
    bool drawParameters = gl.hasExtension("GL_ARB_shader_draw_parameters") || gl.hasVersion(4, 6);
    bool needsBaseVertex = m_program->drawParamsLocation >= 0 && (!indexed || !drawParameters);

    // GL indirect draws have no index buffer offset, and older drivers
    // cannot do them at all. Read the arguments back in those cases.
    // GL before 4.2 requires the base instance field to be zero.
    bool emulate = !gl.features.drawIndirect
      || !gl.features.baseInstance
      || needsBaseVertex
      || (indexed && indexBuffer.offset)
      || (countBuffer && !gl.features.indirectParameters);

    if (emulate) {
      if (countBuffer) {
        uint32_t drawCount = 0;
        readBuffer(*countBuffer, countOffset, sizeof(drawCount), &drawCount);
        count = std::min(count, drawCount);
      }

      for (uint32_t i = 0; i < count; i++) {
        uint32_t args[5] = { };
        readBuffer(argBuffer, offset + VkDeviceSize(i) * stride, argSize, args);

        if (indexed)
          drawIndexed(args[0], args[1], args[2], int32_t(args[3]), args[4]);
        else
          draw(args[0], args[1], args[2], args[3]);
      }

      return;
    }

    prepareDraw(0, 0);

    if (!checkDraw(indexed))
      return;

    GLenum mode = getGlTopology(ia.primitiveTopology);
    GLenum glIndexType = indexType == VK_INDEX_TYPE_UINT16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;

    if (indexed)
      bindIndexBuffer();

    argBuffer.storage->prepareRead(argBuffer.offset + offset, VkDeviceSize(count) * stride);
    gl.glBindBuffer(GL_DRAW_INDIRECT_BUFFER, argBuffer.storage->glName());

    uintptr_t base = uintptr_t(argBuffer.offset + offset);

    // The base vertex lives in the argument buffer, the shader reads it
    // through gl_BaseVertexARB, see needsBaseVertex
    setDrawParams(0, true);

    bool xfb = beginXfb(mode);

    if (countBuffer) {
      gl.glBindBuffer(GL_PARAMETER_BUFFER, countBuffer->storage->glName());
      GLintptr countPtr = GLintptr(countBuffer->offset + countOffset);

      if (indexed)
        gl.glMultiDrawElementsIndirectCount(mode, glIndexType, reinterpret_cast<const void*>(base), countPtr, GLsizei(count), GLsizei(stride));
      else
        gl.glMultiDrawArraysIndirectCount(mode, reinterpret_cast<const void*>(base), countPtr, GLsizei(count), GLsizei(stride));
    } else if (count > 1 && gl.features.multiDrawIndirect) {
      if (indexed)
        gl.glMultiDrawElementsIndirect(mode, glIndexType, reinterpret_cast<const void*>(base), GLsizei(count), GLsizei(stride));
      else
        gl.glMultiDrawArraysIndirect(mode, reinterpret_cast<const void*>(base), GLsizei(count), GLsizei(stride));
    } else {
      for (uint32_t i = 0; i < count; i++) {
        const void* ptr = reinterpret_cast<const void*>(base + uintptr_t(i) * stride);

        if (indexed)
          gl.glDrawElementsIndirect(mode, glIndexType, ptr);
        else
          gl.glDrawArraysIndirect(mode, ptr);
      }
    }

    if (xfb)
      endXfb();

    storageBarrier();
  }


  void GlState::drawAuto(const GlBufferRange& counter, uint32_t divisor, uint32_t bias) {
    if (!counter.storage || !divisor)
      return;

    flushXfb();

    uint32_t bytes = getXfbCounter(counter);

    if (bytes > bias)
      draw((bytes - bias) / divisor, 1, 0, 0);
  }


  static uint32_t packUfloat(float f, uint32_t mantissaBits) {
    uint32_t bits;
    std::memcpy(&bits, &f, sizeof(bits));

    uint32_t mantissaMask = (1u << mantissaBits) - 1u;

    if ((bits & 0x7f800000u) == 0x7f800000u)
      return (bits & 0x007fffffu) ? (31u << mantissaBits) | mantissaMask : (31u << mantissaBits);

    if (bits & 0x80000000u)
      return 0u;

    int32_t exponent = int32_t((bits >> 23) & 0xffu) - 127 + 15;
    uint32_t mantissa = bits & 0x007fffffu;

    if (exponent >= 31)
      return 31u << mantissaBits;

    if (exponent <= 0) {
      // Denormal, the implicit one moves into the mantissa
      if (exponent < -int32_t(mantissaBits))
        return 0u;

      mantissa |= 0x00800000u;
      uint32_t shift = 23u - mantissaBits + uint32_t(1 - exponent);
      return (mantissa + (1u << (shift - 1))) >> shift;
    }

    uint32_t shift = 23u - mantissaBits;
    uint32_t result = (uint32_t(exponent) << mantissaBits) | (mantissa >> shift);
    result += (mantissa >> (shift - 1)) & 1u;
    return std::min(result, (31u << mantissaBits) - 1u);
  }


  bool GlState::packClearValue(GLenum internalFormat, const VkClearColorValue& value, uint32_t* packed) {
    auto snorm = [] (float f, uint32_t bits) {
      float m = float((1u << (bits - 1)) - 1u);
      float v = std::round(std::max(-1.0f, std::min(1.0f, std::isnan(f) ? 0.0f : f)) * m);
      return uint32_t(int32_t(v)) & ((1u << bits) - 1u);
    };

    auto unorm = [] (float f, uint32_t bits) {
      float m = float((1u << bits) - 1u);
      return uint32_t(std::round(std::max(0.0f, std::min(1.0f, std::isnan(f) ? 0.0f : f)) * m));
    };

    const float* f = value.float32;
    const uint32_t* u = value.uint32;

    switch (internalFormat) {
      case GL_R8_SNORM:    packed[0] = snorm(f[0], 8); return true;
      case GL_RG8_SNORM:   packed[0] = snorm(f[0], 8) | snorm(f[1], 8) << 8; return true;
      case GL_RGBA8_SNORM: packed[0] = snorm(f[0], 8) | snorm(f[1], 8) << 8 | snorm(f[2], 8) << 16 | snorm(f[3], 8) << 24; return true;
      case GL_R16_SNORM:   packed[0] = snorm(f[0], 16); return true;
      case GL_RG16_SNORM:  packed[0] = snorm(f[0], 16) | snorm(f[1], 16) << 16; return true;

      case GL_RGBA16_SNORM:
        packed[0] = snorm(f[0], 16) | snorm(f[1], 16) << 16;
        packed[1] = snorm(f[2], 16) | snorm(f[3], 16) << 16;
        return true;

      case GL_RGB10_A2:
        packed[0] = unorm(f[0], 10) | unorm(f[1], 10) << 10 | unorm(f[2], 10) << 20 | unorm(f[3], 2) << 30;
        return true;

      case GL_RGB10_A2UI:
        packed[0] = (u[0] & 0x3ffu) | (u[1] & 0x3ffu) << 10 | (u[2] & 0x3ffu) << 20 | (u[3] & 0x3u) << 30;
        return true;

      case GL_R11F_G11F_B10F:
        packed[0] = packUfloat(f[0], 6) | packUfloat(f[1], 6) << 11 | packUfloat(f[2], 5) << 22;
        return true;

      default:
        return false;
    }
  }


  void GlState::clearBuffer(const GlBufferRange& range, VkFormat format, VkClearColorValue value) {
    flushXfb();
    discardXfbCounters(range);

    if (!range.storage || !range.length)
      return;

    const DxvkFormatInfo* formatInfo = imageFormatInfo(format);
    bool integer = formatInfo->flags.any(DxvkFormatFlag::SampledUInt, DxvkFormatFlag::SampledSInt);

    if (gl.features.clearBufferObject) {
      gl::FormatInfo glFormat = gl::lookupFormat(gl, format);
      GLenum target = GlBufferStorage::transferTarget(gl);

      // Clears only take texture buffer formats (GL 4.6 table 8.16), the
      // others get their element packed here and stored as raw bits
      uint32_t packed[2] = { };

      if (packClearValue(glFormat.internalFormat, value, packed)) {
        uint8_t  bytes = uint8_t(packed[0]);
        uint16_t words = uint16_t(packed[0]);
        const void* data = packed;
        GLenum rawFormat = GL_R32UI, rawData = GL_RED_INTEGER, rawType = GL_UNSIGNED_INT;

        switch (formatInfo->elementSize) {
          case 1: rawFormat = GL_R8UI;  rawType = GL_UNSIGNED_BYTE;  data = &bytes; break;
          case 2: rawFormat = GL_R16UI; rawType = GL_UNSIGNED_SHORT; data = &words; break;
          case 8: rawFormat = GL_RG32UI; rawData = GL_RG_INTEGER; break;
        }

        gl.glBindBuffer(target, range.storage->glName());
        gl.glClearBufferSubData(target, rawFormat, GLintptr(range.offset), GLsizeiptr(range.length),
          rawData, rawType, data);
        return;
      }

      // BGRA buffers are RGBA8 to GL, the swapped order writes BGRA bytes
      GLenum dataFormat = glFormat.format == GL_BGRA ? GLenum(GL_BGRA) : GLenum(GL_RGBA);

      gl.glBindBuffer(target, range.storage->glName());
      gl.glClearBufferSubData(target, glFormat.internalFormat,
        GLintptr(range.offset), GLsizeiptr(range.length),
        integer ? GL_RGBA_INTEGER : dataFormat,
        integer ? GL_UNSIGNED_INT : GL_FLOAT,
        integer ? static_cast<const void*>(value.uint32) : static_cast<const void*>(value.float32));
      return;
    }

    // Without clear_buffer_object, fill on the CPU. Only formats
    // with 32-bit components map straight onto the clear value.
    uint32_t components = uint32_t(formatInfo->elementSize / sizeof(uint32_t));

    if (formatInfo->elementSize % sizeof(uint32_t) || !components || components > 4
     || formatInfo->elementSize != components * sizeof(uint32_t)) {
      Logger::warn(str::format("GL: Cannot clear buffer view with format ", format));
      return;
    }

    std::vector<uint32_t> data(size_t(range.length / sizeof(uint32_t)));

    for (size_t i = 0; i < data.size(); i++)
      data[i] = value.uint32[i % components];

    updateBuffer(range, data.data());
  }


  void GlState::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    flushXfb();

    if (!prepareDispatch())
      return;

    gl.glDispatchCompute(x, y, z);
    gl.glMemoryBarrier(GL_ALL_BARRIER_BITS);
  }


  void GlState::dispatchIndirect(VkDeviceSize offset) {
    flushXfb();

    if (!argBuffer.storage || !prepareDispatch())
      return;

    argBuffer.storage->prepareRead(argBuffer.offset + offset, 3 * sizeof(uint32_t));
    gl.glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, argBuffer.storage->glName());
    gl.glDispatchComputeIndirect(GLintptr(argBuffer.offset + offset));
    gl.glMemoryBarrier(GL_ALL_BARRIER_BITS);
  }


  bool GlState::prepareDispatch() {
    if (!gl.features.computeShader || !shaders[2]) {
      Logger::warn("GL: Compute dispatch without compute shader support");
      return false;
    }

    GlProgramKey key;
    key.cs = shaders[2];
    std::memcpy(key.specConstants, specConstants[1], sizeof(key.specConstants));

    const DxvkShader* stages[] = { key.cs };
    computeBoundMask(stages, 1, key.boundMask);
    computeImageFormats(stages, 1, key.imageFormats);

    GlProgram* program = m_programs.getProgram(key);

    if (!program->valid)
      return false;

    if (m_applied.program != program->id) {
      gl.glUseProgram(program->id);
      m_applied.program = program->id;
    }

    // Graphics programs get picked again at the next draw
    m_program = program;
    applyResources();
    applyPushConstants();
    m_program = nullptr;
    dirty.set(GlDirtyFlag::Program, GlDirtyFlag::PushConstants);

    return true;
  }


  void GlState::setScissorEnabled(bool enabled) {
    if (m_applied.scissor != enabled) {
      if (enabled)
        ::glEnable(GL_SCISSOR_TEST);
      else
        ::glDisable(GL_SCISSOR_TEST);
      m_applied.scissor = enabled;
    }
  }


  static uint16_t floatToHalf(float f) {
    uint32_t x = bit::cast<uint32_t>(f);
    uint32_t sign = (x >> 16) & 0x8000u;
    int32_t exp = int32_t((x >> 23) & 0xFFu) - 127 + 15;
    uint32_t mant = x & 0x7FFFFFu;

    if (((x >> 23) & 0xFFu) == 0xFFu)
      return uint16_t(sign | 0x7C00u | (mant ? 0x200u : 0u));
    if (exp >= 31)
      return uint16_t(sign | 0x7C00u);
    if (exp <= 0) {
      if (exp < -10)
        return uint16_t(sign);
      mant |= 0x800000u;
      return uint16_t(sign | ((mant >> (14 - exp)) + ((mant >> (13 - exp)) & 1u)));
    }

    uint32_t h = sign | (uint32_t(exp) << 10) | (mant >> 13);
    return uint16_t(h + ((mant >> 12) & 1u));
  }


  bool GlState::packClearTexel(
    const gl::FormatInfo&     format,
    const VkClearColorValue&  value,
          std::vector<uint8_t>& texel) {
    uint32_t count = 0;
    uint32_t sources[4] = { 0, 1, 2, 3 };

    bool integer = format.format == GL_RED_INTEGER  || format.format == GL_RG_INTEGER
                || format.format == GL_RGB_INTEGER  || format.format == GL_RGBA_INTEGER
                || format.format == GL_BGRA_INTEGER;

    switch (format.format) {
      case GL_RED_INTEGER:
      case GL_RED:          count = 1; break;
      case GL_RG_INTEGER:
      case GL_RG:           count = 2; break;
      case GL_RGB_INTEGER:
      case GL_RGB:          count = 3; break;
      case GL_RGBA_INTEGER:
      case GL_RGBA:         count = 4; break;
      case GL_BGRA_INTEGER:
      case GL_BGRA:         count = 4; sources[0] = 2; sources[2] = 0; break;
      case GL_LUMINANCE:    count = 1; break;
      case GL_ALPHA:        count = 1; sources[0] = 3; break;

      case GL_LUMINANCE_ALPHA:
        count = 2;

        for (uint32_t i = 0; i < 4; i++) {
          if (format.channels[i] == GL_ALPHA)
            sources[1] = i;
        }
        break;

      default:
        return false;
    }

    texel.clear();

    for (uint32_t i = 0; i < count; i++) {
      uint32_t s = sources[i];
      float f = value.float32[s];

      auto push = [&texel] (const void* data, size_t size) {
        auto bytes = reinterpret_cast<const uint8_t*>(data);
        texel.insert(texel.end(), bytes, bytes + size);
      };

      switch (format.type) {
        case GL_UNSIGNED_BYTE: {
          uint8_t v = integer ? uint8_t(value.uint32[s])
            : format.biasedBits ? uint8_t(int8_t(std::round(std::clamp(f, -1.0f, 1.0f) * 127.0f)) ^ 0x80)
            : uint8_t(std::round(std::clamp(f, 0.0f, 1.0f) * 255.0f));
          push(&v, sizeof(v));
        } break;

        case GL_BYTE: {
          int8_t v = integer ? int8_t(value.int32[s]) : int8_t(std::round(std::clamp(f, -1.0f, 1.0f) * 127.0f));
          push(&v, sizeof(v));
        } break;

        case GL_UNSIGNED_SHORT: {
          uint16_t v = integer ? uint16_t(value.uint32[s])
            : format.biasedBits ? uint16_t(uint16_t(int16_t(std::round(std::clamp(f, -1.0f, 1.0f) * 32767.0f))) ^ 0x8000u)
            : uint16_t(std::round(std::clamp(f, 0.0f, 1.0f) * 65535.0f));
          push(&v, sizeof(v));
        } break;

        case GL_SHORT: {
          int16_t v = integer ? int16_t(value.int32[s]) : int16_t(std::round(std::clamp(f, -1.0f, 1.0f) * 32767.0f));
          push(&v, sizeof(v));
        } break;

        case GL_UNSIGNED_INT:
        case GL_INT:
          push(&value.uint32[s], sizeof(uint32_t));
          break;

        case GL_HALF_FLOAT: {
          uint16_t v = floatToHalf(f);
          push(&v, sizeof(v));
        } break;

        case GL_FLOAT:
          push(&f, sizeof(f));
          break;

        default:
          return false;
      }
    }

    return true;
  }


  void GlState::clearViewByUpload(
          DxvkImageView*      view,
    const VkClearColorValue&  value,
    const VkRect2D*           rect) {
    GlTexture* texture = view->image()->glTexture();
    gl::FormatInfo format = gl::lookupFormat(gl, view->info().format);

    std::vector<uint8_t> texel;

    if (format.compressed || !packClearTexel(format, value, texel)) {
      Logger::warn(str::format("GL: Cannot clear format ", view->info().format, " without rendering"));
      return;
    }

    const DxvkImageViewCreateInfo& viewInfo = view->info();
    VkExtent3D extent = view->mipLevelExtent(0);
    VkRect2D area = rect ? *rect : VkRect2D { { 0, 0 }, { extent.width, extent.height } };

    std::vector<uint8_t> data(texel.size() * area.extent.width * area.extent.height);

    for (size_t i = 0; i < data.size(); i += texel.size())
      std::memcpy(&data[i], texel.data(), texel.size());

    bool is3D = texture->target() == GL_TEXTURE_3D;
    uint32_t layerCount = is3D ? extent.depth : std::max(viewInfo.numLayers, 1u);

    gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    ::glBindTexture(texture->target(), texture->name());
    std::memset(m_applied.textures, 0, sizeof(m_applied.textures));

    ::glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    ::glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    for (uint32_t i = 0; i < layerCount; i++) {
      uint32_t layer = viewInfo.minLayer + i;
      GLenum target = texture->target();

      if (target == GL_TEXTURE_2D_ARRAY || target == GL_TEXTURE_CUBE_MAP_ARRAY || is3D) {
        gl.glTexSubImage3D(target, GLint(viewInfo.minLevel), area.offset.x, area.offset.y, GLint(is3D ? i : layer),
          GLsizei(area.extent.width), GLsizei(area.extent.height), 1, format.format, format.type, data.data());
      } else {
        if (target == GL_TEXTURE_CUBE_MAP)
          target = GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer;

        ::glTexSubImage2D(target, GLint(viewInfo.minLevel), area.offset.x, area.offset.y,
          GLsizei(area.extent.width), GLsizei(area.extent.height), format.format, format.type, data.data());
      }
    }
  }


  void GlState::clearView(
          DxvkImageView*      view,
          VkImageAspectFlags  aspects,
          VkClearValue        value,
    const VkRect2D*           rect) {
    flushXfb();

    const DxvkFormatInfo* format = view->formatInfo();
    bool color = aspects & VK_IMAGE_ASPECT_COLOR_BIT;

    // Formats GL cannot attach, such as the luminance and biased
    // signed fallbacks, get the cleared texels uploaded instead
    if (color && !gl::isFormatRenderable(gl, view->info().format)) {
      clearViewByUpload(view, value.color, rect);
      return;
    }

    bindScratchFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFbo);
    m_applied.fbo = m_drawFbo;

    GLenum attachment = color ? GL_COLOR_ATTACHMENT0 : getAttachmentPoint(format);

    if (color) {
      GLenum buffer = GL_COLOR_ATTACHMENT0;
      gl.glDrawBuffers(1, &buffer);
    } else {
      GLenum none = GL_NONE;
      gl.glDrawBuffers(1, &none);
    }

    if (rect) {
      setScissorEnabled(true);
      ::glScissor(rect->offset.x, rect->offset.y, GLsizei(rect->extent.width), GLsizei(rect->extent.height));
      dirty.set(GlDirtyFlag::Viewport);
    } else {
      setScissorEnabled(false);
    }

    if (gl.features.framebufferSrgb) {
      bool srgb = isSrgbFormat(view->info().format);

      if (srgb != m_applied.srgbWrite) {
        if (srgb) ::glEnable(GL_FRAMEBUFFER_SRGB);
        else      ::glDisable(GL_FRAMEBUFFER_SRGB);
        m_applied.srgbWrite = srgb;
      }
    }

    // Clears ignore write masks in Vulkan. Rasterizer discard is
    // only ever on inside transform feedback draws.
    bool depth   = aspects & VK_IMAGE_ASPECT_DEPTH_BIT;
    bool stencil = aspects & VK_IMAGE_ASPECT_STENCIL_BIT;

    if (color) {
      ::glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      if (gl.glColorMaski)
        gl.glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      dirty.set(GlDirtyFlag::Blend);
    } else {
      if (depth)
        ::glDepthMask(GL_TRUE);
      if (stencil)
        gl.glStencilMaskSeparate(GL_FRONT_AND_BACK, ~0u);
      dirty.set(GlDirtyFlag::DepthStencil);
    }

    // Integer targets take the matching clear call, the float one
    // gives undefined results there.
    bool sint = format->flags.test(DxvkFormatFlag::SampledSInt);
    bool uint = format->flags.test(DxvkFormatFlag::SampledUInt);

    // Every layer of the view, a 3D view covers every slice
    const DxvkImageViewCreateInfo& viewInfo = view->info();
    uint32_t layerCount = viewInfo.numLayers;

    if (view->image()->info().type == VK_IMAGE_TYPE_3D && viewInfo.type == VK_IMAGE_VIEW_TYPE_3D)
      layerCount = view->mipLevelExtent(0).depth;

    for (uint32_t layer = 0; layer < std::max(layerCount, 1u); layer++) {
      attachView(GL_DRAW_FRAMEBUFFER, attachment, view, layer);

      if (color) {
        if (uint && gl.glClearBufferuiv) {
          gl.glClearBufferuiv(GL_COLOR, 0, value.color.uint32);
        } else if (sint && gl.glClearBufferiv) {
          gl.glClearBufferiv(GL_COLOR, 0, value.color.int32);
        } else if (gl.glClearBufferfv) {
          gl.glClearBufferfv(GL_COLOR, 0, value.color.float32);
        } else {
          ::glClearColor(value.color.float32[0], value.color.float32[1], value.color.float32[2], value.color.float32[3]);
          ::glClear(GL_COLOR_BUFFER_BIT);
        }
      } else if (gl.glClearBufferfi) {
        if (depth && stencil) {
          gl.glClearBufferfi(GL_DEPTH_STENCIL, 0, value.depthStencil.depth, GLint(value.depthStencil.stencil));
        } else if (depth) {
          gl.glClearBufferfv(GL_DEPTH, 0, &value.depthStencil.depth);
        } else if (stencil) {
          GLint s = GLint(value.depthStencil.stencil);
          gl.glClearBufferiv(GL_STENCIL, 0, &s);
        }
      } else {
        GLbitfield mask = 0;

        if (depth) {
          ::glClearDepth(value.depthStencil.depth);
          mask |= GL_DEPTH_BUFFER_BIT;
        }

        if (stencil) {
          ::glClearStencil(GLint(value.depthStencil.stencil));
          mask |= GL_STENCIL_BUFFER_BIT;
        }

        ::glClear(mask);
      }
    }

    // Do not keep the texture attached to the scratch framebuffer.
    if (color)
      gl.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    else
      gl.glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, getAttachmentPoint(format), GL_RENDERBUFFER, 0);

    setScissorEnabled(true);
    dirty.set(GlDirtyFlag::Framebuffer, GlDirtyFlag::Viewport);
  }


  void GlState::blitImage(
          DxvkImage*          dstImage,
          DxvkImage*          srcImage,
    const VkImageBlit&        region,
          VkFilter            filter,
          VkFormat            format) {
    flushXfb();

    VkImageAspectFlags aspects = region.srcSubresource.aspectMask;

    GLbitfield mask = 0;
    GLenum attachment = GL_COLOR_ATTACHMENT0;

    if (aspects & VK_IMAGE_ASPECT_COLOR_BIT) {
      mask = GL_COLOR_BUFFER_BIT;
    } else {
      if (aspects & VK_IMAGE_ASPECT_DEPTH_BIT)   mask |= GL_DEPTH_BUFFER_BIT;
      if (aspects & VK_IMAGE_ASPECT_STENCIL_BIT) mask |= GL_STENCIL_BUFFER_BIT;
      attachment = getAttachmentPoint(srcImage->formatInfo());
      filter = VK_FILTER_NEAREST;
    }

    setScissorEnabled(false);

    // Vulkan blits and resolves decode sRGB sources and encode sRGB
    // destinations, so filtering and averaging happen in linear space.
    // GL does the same with FRAMEBUFFER_SRGB on (GL 4.6 section 18.3.1).
    if (gl.features.framebufferSrgb) {
      // A resolve may name the format to resolve in, the images are
      // typeless then. Their storage is sRGB if any view is (see
      // GlTexture::create), so GL can decode.
      bool srgb = format != VK_FORMAT_UNDEFINED
        ? isSrgbFormat(format)
        : isSrgbFormat(srcImage->info().format) || isSrgbFormat(dstImage->info().format);

      if (m_applied.srgbWrite != srgb) {
        if (srgb) ::glEnable(GL_FRAMEBUFFER_SRGB);
        else      ::glDisable(GL_FRAMEBUFFER_SRGB);
        m_applied.srgbWrite = srgb;
      }
    }

    uint32_t layers = std::max(region.srcSubresource.layerCount, 1u);

    // GL resolves multisampled images only into the same rectangle
    // of an image with the same format (GL 4.6 section 18.3.1), the
    // Vulkan resolve and blit commands have neither restriction.
    // Resolve the source rectangle into scratch memory first then.
    GlTexture* srcTexture = srcImage->glTexture();
    GlTexture* dstTexture = dstImage->glTexture();

    bool srcMultisampled = srcImage->info().sampleCount > VK_SAMPLE_COUNT_1_BIT;
    bool dstMultisampled = dstImage->info().sampleCount > VK_SAMPLE_COUNT_1_BIT;

    int32_t sx0 = std::min(region.srcOffsets[0].x, region.srcOffsets[1].x);
    int32_t sy0 = std::min(region.srcOffsets[0].y, region.srcOffsets[1].y);
    int32_t sx1 = std::max(region.srcOffsets[0].x, region.srcOffsets[1].x);
    int32_t sy1 = std::max(region.srcOffsets[0].y, region.srcOffsets[1].y);

    bool sameRect = region.srcOffsets[0].x == region.dstOffsets[0].x && region.srcOffsets[0].y == region.dstOffsets[0].y
                 && region.srcOffsets[1].x == region.dstOffsets[1].x && region.srcOffsets[1].y == region.dstOffsets[1].y;

    bool resolveFirst = srcMultisampled && !dstMultisampled
      && (!sameRect || srcTexture->internalFormat() != dstTexture->internalFormat());

    // Drawing into a multisampled image has the same restrictions,
    // so blit into scratch memory and copy that into the same rectangle
    bool spreadAfter = dstMultisampled && !srcMultisampled
      && (!sameRect || srcTexture->internalFormat() != dstTexture->internalFormat());

    int32_t dx0 = std::min(region.dstOffsets[0].x, region.dstOffsets[1].x);
    int32_t dy0 = std::min(region.dstOffsets[0].y, region.dstOffsets[1].y);
    int32_t dx1 = std::max(region.dstOffsets[0].x, region.dstOffsets[1].x);
    int32_t dy1 = std::max(region.dstOffsets[0].y, region.dstOffsets[1].y);

    GLuint scratch = 0;

    if (resolveFirst) {
      VkExtent3D level = srcImage->mipLevelExtent(region.srcSubresource.mipLevel);
      scratch = getResolveScratch(srcTexture->internalFormat(), level.width, level.height);
    } else if (spreadAfter) {
      VkExtent3D level = dstImage->mipLevelExtent(region.dstSubresource.mipLevel);
      scratch = getResolveScratch(dstTexture->internalFormat(), level.width, level.height);
    }

    for (uint32_t layer = 0; layer < layers; layer++) {
      if (resolveFirst) {
        bindScratchFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
        attachSubresource(GL_READ_FRAMEBUFFER, attachment, srcImage,
          region.srcSubresource.mipLevel, region.srcSubresource.baseArrayLayer + layer);

        bindScratchFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFbo);
        gl.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, attachment, GL_TEXTURE_2D, scratch, 0);

        if (attachment == GL_COLOR_ATTACHMENT0) {
          GLenum buffer = GL_COLOR_ATTACHMENT0;
          ::glReadBuffer(GL_COLOR_ATTACHMENT0);
          gl.glDrawBuffers(1, &buffer);
        }

        gl.glBlitFramebuffer(sx0, sy0, sx1, sy1, sx0, sy0, sx1, sy1, mask, GL_NEAREST);

        // Then blit from the scratch texture as if it were the source
        bindScratchFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
        gl.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, attachment, GL_TEXTURE_2D, scratch, 0);
      } else {
        bindScratchFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
        attachSubresource(GL_READ_FRAMEBUFFER, attachment, srcImage,
          region.srcSubresource.mipLevel, region.srcSubresource.baseArrayLayer + layer);
      }

      if (attachment == GL_COLOR_ATTACHMENT0)
        ::glReadBuffer(GL_COLOR_ATTACHMENT0);

      bindScratchFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFbo);

      if (spreadAfter) {
        gl.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, attachment, GL_TEXTURE_2D, scratch, 0);
      } else {
        attachSubresource(GL_DRAW_FRAMEBUFFER, attachment, dstImage,
          region.dstSubresource.mipLevel, region.dstSubresource.baseArrayLayer + layer);
      }

      if (attachment == GL_COLOR_ATTACHMENT0) {
        GLenum buffer = GL_COLOR_ATTACHMENT0;
        gl.glDrawBuffers(1, &buffer);
      }

      gl.glBlitFramebuffer(
        region.srcOffsets[0].x, region.srcOffsets[0].y,
        region.srcOffsets[1].x, region.srcOffsets[1].y,
        region.dstOffsets[0].x, region.dstOffsets[0].y,
        region.dstOffsets[1].x, region.dstOffsets[1].y,
        mask, filter == VK_FILTER_LINEAR ? GL_LINEAR : GL_NEAREST);

      if (spreadAfter) {
        bindScratchFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
        gl.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, attachment, GL_TEXTURE_2D, scratch, 0);

        bindScratchFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFbo);
        attachSubresource(GL_DRAW_FRAMEBUFFER, attachment, dstImage,
          region.dstSubresource.mipLevel, region.dstSubresource.baseArrayLayer + layer);

        if (attachment == GL_COLOR_ATTACHMENT0) {
          GLenum buffer = GL_COLOR_ATTACHMENT0;
          ::glReadBuffer(GL_COLOR_ATTACHMENT0);
          gl.glDrawBuffers(1, &buffer);
        }

        gl.glBlitFramebuffer(dx0, dy0, dx1, dy1, dx0, dy0, dx1, dy1, mask, GL_NEAREST);
      }
    }

    m_applied.fbo = m_drawFbo;
    setScissorEnabled(true);
    dirty.set(GlDirtyFlag::Framebuffer, GlDirtyFlag::Viewport);
  }


  GLuint GlState::getDefaultSampler() {
    if (m_defaultSampler)
      return m_defaultSampler;

    // Same as DxvkUnboundResources::createSampler
    gl.glGenSamplers(1, &m_defaultSampler);
    gl.glSamplerParameteri(m_defaultSampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    gl.glSamplerParameteri(m_defaultSampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl.glSamplerParameteri(m_defaultSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl.glSamplerParameteri(m_defaultSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl.glSamplerParameteri(m_defaultSampler, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    gl.glSamplerParameterf(m_defaultSampler, GL_TEXTURE_MIN_LOD, -256.0f);
    gl.glSamplerParameterf(m_defaultSampler, GL_TEXTURE_MAX_LOD,  256.0f);
    return m_defaultSampler;
  }


  GLuint64 GlState::getTextureHandle(GLuint texture, GLuint sampler, GLenum target) {
    uint64_t key = (uint64_t(texture) << 32) | sampler;
    auto entry = m_textureHandles.find(key);

    if (entry != m_textureHandles.end())
      return entry->second ? entry->second : getNullTextureHandle(target);

    GLuint64 handle = sampler
      ? gl.glGetTextureSamplerHandleARB(texture, sampler)
      : gl.glGetTextureHandleARB(texture);

    if (handle)
      gl.glMakeTextureHandleResidentARB(handle);

    m_textureHandles.emplace(key, handle);
    return handle ? handle : getNullTextureHandle(target);
  }


  GLuint64 GlState::getNullTextureHandle(GLenum target) {
    auto entry = m_nullTextures.find(target);

    if (entry != m_nullTextures.end())
      return entry->second.second;

    // Handle zero is undefined to sample, like unbound
    // descriptors on Vulkan these read zero instead
    static const uint32_t zero[6] = { };
    GLint unit = handleUnit();

    GLuint texture = 0;
    ::glGenTextures(1, &texture);
    gl.glActiveTexture(GL_TEXTURE0 + unit);
    ::glBindTexture(target, texture);
    gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

    switch (target) {
      case GL_TEXTURE_2D_MULTISAMPLE:
        gl.glTexStorage2DMultisample(target, 1, GL_RGBA8, 1, 1, GL_TRUE);
        break;

      case GL_TEXTURE_2D_MULTISAMPLE_ARRAY:
        gl.glTexStorage3DMultisample(target, 1, GL_RGBA8, 1, 1, 1, GL_TRUE);
        break;

      case GL_TEXTURE_CUBE_MAP:
        gl.glTexStorage2D(target, 1, GL_RGBA8, 1, 1);

        for (uint32_t i = 0; i < 6; i++)
          ::glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, zero);
        break;

      case GL_TEXTURE_2D_ARRAY:
      case GL_TEXTURE_CUBE_MAP_ARRAY:
      case GL_TEXTURE_3D: {
        GLsizei depth = target == GL_TEXTURE_CUBE_MAP_ARRAY ? 6 : 1;
        gl.glTexStorage3D(target, 1, GL_RGBA8, 1, 1, depth);
        gl.glTexSubImage3D(target, 0, 0, 0, 0, 1, 1, depth, GL_RGBA, GL_UNSIGNED_BYTE, zero);
      } break;

      default:
        target = GL_TEXTURE_2D;
        ::glBindTexture(target, texture);
        gl.glTexStorage2D(target, 1, GL_RGBA8, 1, 1);
        ::glTexSubImage2D(target, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, zero);
        break;
    }

    if (target != GL_TEXTURE_2D_MULTISAMPLE && target != GL_TEXTURE_2D_MULTISAMPLE_ARRAY) {
      ::glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      ::glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }

    m_applied.textures[unit] = texture;
    m_applied.textureTargets[unit] = target;

    GLuint64 handle = gl.glGetTextureHandleARB(texture);
    gl.glMakeTextureHandleResidentARB(handle);

    m_nullTextures.emplace(target, std::make_pair(texture, handle));
    return handle;
  }


  GLuint GlState::getResolveScratch(GLenum internalFormat, uint32_t width, uint32_t height) {
    if (m_resolveScratch.texture && m_resolveScratch.format == internalFormat
     && m_resolveScratch.width >= width && m_resolveScratch.height >= height)
      return m_resolveScratch.texture;

    if (m_resolveScratch.texture) {
      ::glDeleteTextures(1, &m_resolveScratch.texture);
      forgetTexture(m_resolveScratch.texture);
    }

    width  = std::max(width,  m_resolveScratch.format == internalFormat ? m_resolveScratch.width  : 0u);
    height = std::max(height, m_resolveScratch.format == internalFormat ? m_resolveScratch.height : 0u);

    ::glGenTextures(1, &m_resolveScratch.texture);
    ::glBindTexture(GL_TEXTURE_2D, m_resolveScratch.texture);
    std::memset(m_applied.textures, 0, sizeof(m_applied.textures));

    // Any format works with null data, the type only has to be valid
    GLenum format = GL_RGBA;
    GLenum type = GL_UNSIGNED_BYTE;

    switch (internalFormat) {
      case GL_DEPTH_COMPONENT16:
      case GL_DEPTH_COMPONENT24:
      case GL_DEPTH_COMPONENT32F:
        format = GL_DEPTH_COMPONENT;
        type = GL_FLOAT;
        break;

      case GL_DEPTH24_STENCIL8:
        format = GL_DEPTH_STENCIL;
        type = GL_UNSIGNED_INT_24_8;
        break;

      case GL_DEPTH32F_STENCIL8:
        format = GL_DEPTH_STENCIL;
        type = GL_FLOAT_32_UNSIGNED_INT_24_8_REV;
        break;
    }

    gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    ::glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, GLsizei(width), GLsizei(height), 0, format, type, nullptr);
    ::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    m_resolveScratch.format = internalFormat;
    m_resolveScratch.width  = width;
    m_resolveScratch.height = height;
    return m_resolveScratch.texture;
  }


  void GlState::copyImage(
          DxvkImage*          dstImage,
          VkImageSubresourceLayers dstSubresource,
          VkOffset3D          dstOffset,
          DxvkImage*          srcImage,
          VkImageSubresourceLayers srcSubresource,
          VkOffset3D          srcOffset,
          VkExtent3D          extent) {
    flushXfb();

    GlTexture* src = srcImage->glTexture();
    GlTexture* dst = dstImage->glTexture();

    if (src->isDecoded() || dst->isDecoded()) {
      if (!src->isDecoded() || !dst->isDecoded()) {
        Logger::err("GL: Copies between block compressed 3D images and other images are not supported");
        return;
      }

      // Copy the original blocks along with the texels
      const DxvkFormatInfo* formatInfo = srcImage->formatInfo();
      VkExtent3D blocks = util::computeBlockCount(extent, formatInfo->blockSize);
      VkExtent3D srcLevel = src->decodedBlockCount(srcSubresource.mipLevel);
      VkExtent3D dstLevel = dst->decodedBlockCount(dstSubresource.mipLevel);
      const std::vector<char>& srcBlocks = src->decodedBlocks(srcSubresource.mipLevel);
      std::vector<char>& dstBlocks = dst->decodedBlocks(dstSubresource.mipLevel);
      size_t blockSize = formatInfo->elementSize;

      for (uint32_t z = 0; z < std::max(extent.depth, 1u); z++) {
        for (uint32_t y = 0; y < blocks.height; y++) {
          size_t srcRow = ((uint32_t(srcOffset.z) + z) * srcLevel.height + uint32_t(srcOffset.y) / formatInfo->blockSize.height + y) * srcLevel.width
                        + uint32_t(srcOffset.x) / formatInfo->blockSize.width;
          size_t dstRow = ((uint32_t(dstOffset.z) + z) * dstLevel.height + uint32_t(dstOffset.y) / formatInfo->blockSize.height + y) * dstLevel.width
                        + uint32_t(dstOffset.x) / formatInfo->blockSize.width;
          std::memcpy(&dstBlocks[dstRow * blockSize], &srcBlocks[srcRow * blockSize], blocks.width * blockSize);
        }
      }
    }

    // Block aligned extents may run past the edge of small mip levels,
    // GL only accepts regions inside the image (GL 4.6 section 18.3.3).
    // Clip on the sides whose texels the extent counts.
    gl::FormatInfo srcGl = gl::lookupFormat(gl, srcImage->info().format);
    gl::FormatInfo dstGl = gl::lookupFormat(gl, dstImage->info().format);
    bool srcBlocks = srcGl.compressed && !src->isDecoded();
    bool dstBlocks = dstGl.compressed && !dst->isDecoded();

    VkExtent3D srcLevelExtent = srcImage->mipLevelExtent(srcSubresource.mipLevel);
    VkExtent3D dstLevelExtent = dstImage->mipLevelExtent(dstSubresource.mipLevel);

    extent.width  = std::min(extent.width,  srcLevelExtent.width  - uint32_t(srcOffset.x));
    extent.height = std::min(extent.height, srcLevelExtent.height - uint32_t(srcOffset.y));

    if (srcBlocks == dstBlocks) {
      extent.width  = std::min(extent.width,  dstLevelExtent.width  - uint32_t(dstOffset.x));
      extent.height = std::min(extent.height, dstLevelExtent.height - uint32_t(dstOffset.y));
    }

    // GL only copies depth into the same depth format, while D3D copies
    // between depth and color formats of one family, like D16 and R16
    bool srcDepth = srcImage->formatInfo()->aspectMask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT);
    bool dstDepth = dstImage->formatInfo()->aspectMask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT);

    if (srcDepth != dstDepth) {
      copyImageDepthColor(dstImage, dstSubresource, dstOffset, srcImage, srcSubresource, srcOffset, extent);
      return;
    }

    if (gl.features.copyImage && !src->isRenderbuffer() && !dst->isRenderbuffer()) {
      bool src3D = src->target() == GL_TEXTURE_3D;
      bool dst3D = dst->target() == GL_TEXTURE_3D;

      gl.glCopyImageSubData(
        src->name(), src->target(), GLint(srcSubresource.mipLevel),
        srcOffset.x, srcOffset.y, src3D ? srcOffset.z : GLint(srcSubresource.baseArrayLayer),
        dst->name(), dst->target(), GLint(dstSubresource.mipLevel),
        dstOffset.x, dstOffset.y, dst3D ? dstOffset.z : GLint(dstSubresource.baseArrayLayer),
        GLsizei(extent.width), GLsizei(extent.height),
        GLsizei(src3D ? extent.depth : std::max(srcSubresource.layerCount, 1u)));
      return;
    }

    gl::FormatInfo format = gl::lookupFormat(gl, srcImage->info().format);

    if (format.compressed && !src->isDecoded()) {
      // No copy_image, compressed data goes through client memory.
      // Read whole source levels and write the block rectangle row by
      // row, compressed uploads have no row length before GL 4.2.
      const DxvkFormatInfo* formatInfo = srcImage->formatInfo();
      VkExtent3D srcLevel = srcImage->mipLevelExtent(srcSubresource.mipLevel);
      VkExtent3D srcBlocks = util::computeBlockCount(srcLevel, formatInfo->blockSize);
      VkExtent3D regionBlocks = util::computeBlockCount(extent, formatInfo->blockSize);
      VkDeviceSize srcPitch = srcBlocks.width * formatInfo->elementSize;
      VkDeviceSize srcSlice = srcPitch * srcBlocks.height;
      VkDeviceSize rowSize = regionBlocks.width * formatInfo->elementSize;

      bool src3D = src->target() == GL_TEXTURE_3D;
      bool dst3D = dst->target() == GL_TEXTURE_3D;
      uint32_t count = src3D ? std::max(extent.depth, 1u) : std::max(srcSubresource.layerCount, 1u);

      uint32_t sbx = uint32_t(srcOffset.x) / formatInfo->blockSize.width;
      uint32_t sby = uint32_t(srcOffset.y) / formatInfo->blockSize.height;

      gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
      gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

      std::vector<char> level;

      for (uint32_t i = 0; i < count; i++) {
        const char* slice = nullptr;
        ::glBindTexture(src->target(), src->name());

        if (src->target() == GL_TEXTURE_CUBE_MAP) {
          level.resize(size_t(srcSlice));
          gl.glGetCompressedTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X + srcSubresource.baseArrayLayer + i,
            GLint(srcSubresource.mipLevel), level.data());
          slice = level.data();
        } else {
          if (level.empty()) {
            uint32_t layers = src3D ? srcBlocks.depth : srcImage->info().numLayers;
            level.resize(size_t(srcSlice * layers));
            gl.glGetCompressedTexImage(src->target(), GLint(srcSubresource.mipLevel), level.data());
          }

          uint32_t index = src3D ? uint32_t(srcOffset.z) + i : srcSubresource.baseArrayLayer + i;
          slice = level.data() + index * srcSlice;
        }

        ::glBindTexture(dst->target(), dst->name());

        uint32_t dstLayer = dstSubresource.baseArrayLayer + i;
        GLenum dstTarget = dst->target() == GL_TEXTURE_CUBE_MAP
          ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + dstLayer : dst->target();

        for (uint32_t row = 0; row < regionBlocks.height; row++) {
          const char* rowData = slice + (sby + row) * srcPitch + sbx * formatInfo->elementSize;
          GLint y = dstOffset.y + GLint(row * formatInfo->blockSize.height);
          GLsizei h = GLsizei(std::min(formatInfo->blockSize.height, extent.height - row * formatInfo->blockSize.height));

          if (dstTarget == GL_TEXTURE_2D_ARRAY || dstTarget == GL_TEXTURE_CUBE_MAP_ARRAY || dstTarget == GL_TEXTURE_3D) {
            GLint z = dst3D ? GLint(dstOffset.z + i) : GLint(dstLayer);
            gl.glCompressedTexSubImage3D(dstTarget, GLint(dstSubresource.mipLevel), dstOffset.x, y, z,
              GLsizei(extent.width), h, 1, dst->internalFormat(), GLsizei(rowSize), rowData);
          } else {
            gl.glCompressedTexSubImage2D(dstTarget, GLint(dstSubresource.mipLevel), dstOffset.x, y,
              GLsizei(extent.width), h, dst->internalFormat(), GLsizei(rowSize), rowData);
          }
        }
      }

      std::memset(m_applied.textures, 0, sizeof(m_applied.textures));
      return;
    }

    // One blit per layer, or per slice for 3D images
    bool src3D = src->target() == GL_TEXTURE_3D;
    uint32_t count = src3D ? std::max(extent.depth, 1u) : 1u;

    for (uint32_t i = 0; i < count; i++) {
      VkImageBlit region;
      region.srcSubresource = srcSubresource;
      region.dstSubresource = dstSubresource;

      if (src3D) {
        region.srcSubresource.baseArrayLayer = uint32_t(srcOffset.z) + i;
        region.srcSubresource.layerCount = 1;
      }

      if (dst->target() == GL_TEXTURE_3D) {
        region.dstSubresource.baseArrayLayer = uint32_t(dstOffset.z) + i;
        region.dstSubresource.layerCount = 1;
      }

      region.srcOffsets[0] = { srcOffset.x, srcOffset.y, 0 };
      region.srcOffsets[1] = { srcOffset.x + int32_t(extent.width), srcOffset.y + int32_t(extent.height), 1 };
      region.dstOffsets[0] = { dstOffset.x, dstOffset.y, 0 };
      region.dstOffsets[1] = { dstOffset.x + int32_t(extent.width), dstOffset.y + int32_t(extent.height), 1 };

      blitImage(dstImage, srcImage, region, VK_FILTER_NEAREST);
    }
  }


  void GlState::copyImageDepthColor(
          DxvkImage*          dstImage,
          VkImageSubresourceLayers dstSubresource,
          VkOffset3D          dstOffset,
          DxvkImage*          srcImage,
          VkImageSubresourceLayers srcSubresource,
          VkOffset3D          srcOffset,
          VkExtent3D          extent) {
    const DxvkFormatInfo* srcInfo = srcImage->formatInfo();
    const DxvkFormatInfo* dstInfo = dstImage->formatInfo();

    gl::FormatInfo srcGl = gl::lookupFormat(gl, srcImage->info().format);
    gl::FormatInfo dstGl = gl::lookupFormat(gl, dstImage->info().format);

    // Only single aspect formats of the same size, whose texels can be
    // read and written back with the same bits
    bool srcDepth = srcInfo->aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT;
    VkImageAspectFlags stencil = (srcInfo->aspectMask | dstInfo->aspectMask) & VK_IMAGE_ASPECT_STENCIL_BIT;

    if (stencil || srcInfo->elementSize != dstInfo->elementSize
     || srcGl.compressed || dstGl.compressed || srcGl.biasedBits || dstGl.biasedBits) {
      Logger::warn(str::format("GL: Cannot copy ", srcImage->info().format, " to ", dstImage->info().format));
      return;
    }

    GlTexture* src = srcImage->glTexture();
    GlTexture* dst = dstImage->glTexture();

    bool src3D = src->target() == GL_TEXTURE_3D;
    bool dst3D = dst->target() == GL_TEXTURE_3D;
    uint32_t count = src3D ? std::max(extent.depth, 1u) : std::max(srcSubresource.layerCount, 1u);

    GLsizeiptr layerSize = GLsizeiptr(extent.width) * GLsizeiptr(extent.height) * GLsizeiptr(srcInfo->elementSize);

    GLuint buffer = 0;
    gl.glGenBuffers(1, &buffer);
    gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
    gl.glBufferData(GL_PIXEL_PACK_BUFFER, layerSize * GLsizeiptr(count), nullptr, GL_STREAM_COPY);

    bindScratchFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
    ::glReadBuffer(srcDepth ? GL_NONE : GL_COLOR_ATTACHMENT0);

    for (uint32_t i = 0; i < count; i++) {
      uint32_t layer = src3D ? uint32_t(srcOffset.z) + i : srcSubresource.baseArrayLayer + i;

      attachSubresource(GL_READ_FRAMEBUFFER, srcDepth ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0,
        srcImage, srcSubresource.mipLevel, layer);

      ::glReadPixels(srcOffset.x, srcOffset.y, GLsizei(extent.width), GLsizei(extent.height),
        srcGl.format, srcGl.type, reinterpret_cast<void*>(layerSize * GLsizeiptr(i)));
    }

    gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
    ::glBindTexture(dst->target(), dst->name());

    for (uint32_t i = 0; i < count; i++) {
      uint32_t layer = dstSubresource.baseArrayLayer + i;
      GLint level = GLint(dstSubresource.mipLevel);
      const void* offset = reinterpret_cast<const void*>(layerSize * GLsizeiptr(i));

      switch (dst->target()) {
        case GL_TEXTURE_2D_ARRAY:
        case GL_TEXTURE_CUBE_MAP_ARRAY:
        case GL_TEXTURE_3D:
          gl.glTexSubImage3D(dst->target(), level, dstOffset.x, dstOffset.y,
            dst3D ? dstOffset.z + GLint(i) : GLint(layer), GLsizei(extent.width), GLsizei(extent.height), 1,
            dstGl.format, dstGl.type, offset);
          break;

        case GL_TEXTURE_CUBE_MAP:
          ::glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer, level, dstOffset.x, dstOffset.y,
            GLsizei(extent.width), GLsizei(extent.height), dstGl.format, dstGl.type, offset);
          break;

        default:
          ::glTexSubImage2D(dst->target(), level, dstOffset.x, dstOffset.y,
            GLsizei(extent.width), GLsizei(extent.height), dstGl.format, dstGl.type, offset);
      }
    }

    gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    gl.glDeleteBuffers(1, &buffer);
    forgetBuffer(buffer);

    std::memset(m_applied.textures, 0, sizeof(m_applied.textures));
    dirty.set(GlDirtyFlag::Framebuffer);
  }


  void GlState::resolveImage(
          DxvkImage*          dstImage,
          DxvkImage*          srcImage,
    const VkImageResolve&     region,
          VkImageAspectFlags  aspects,
          VkFormat            format) {
    flushXfb();

    VkImageBlit blit;
    blit.srcSubresource = region.srcSubresource;
    blit.dstSubresource = region.dstSubresource;
    blit.srcSubresource.aspectMask = aspects;
    blit.dstSubresource.aspectMask = aspects;
    blit.srcOffsets[0] = region.srcOffset;
    blit.srcOffsets[1] = { region.srcOffset.x + int32_t(region.extent.width), region.srcOffset.y + int32_t(region.extent.height), 1 };
    blit.dstOffsets[0] = region.dstOffset;
    blit.dstOffsets[1] = { region.dstOffset.x + int32_t(region.extent.width), region.dstOffset.y + int32_t(region.extent.height), 1 };

    blitImage(dstImage, srcImage, blit, VK_FILTER_NEAREST, format);
  }


  namespace {

    // Bytes per texel the Vulkan buffer layout uses for an aspect
    uint32_t aspectTexelSize(const DxvkFormatInfo* format, VkImageAspectFlags aspect) {
      if (aspect == VK_IMAGE_ASPECT_STENCIL_BIT)
        return 1;

      if (aspect == VK_IMAGE_ASPECT_DEPTH_BIT) {
        // D16 packs into two bytes, everything else into four
        return format->elementSize == 2 || format->elementSize == 3 ? 2 : 4;
      }

      return format->elementSize;
    }

    bool isD24(VkFormat format) {
      return format == VK_FORMAT_D24_UNORM_S8_UINT
          || format == VK_FORMAT_X8_D24_UNORM_PACK32;
    }

  }


  void GlState::copyBufferToImage(
          DxvkImage*          dstImage,
          VkImageSubresourceLayers dstSubresource,
          VkOffset3D          dstOffset,
          VkExtent3D          dstExtent,
    const GlBufferRange&      src,
          VkDeviceSize        rowPitch,
          VkDeviceSize        slicePitch,
          VkFormat            format) {
    flushXfb();
    resolveXfbCounters(src);

    GlTexture* texture = dstImage->glTexture();

    if (texture->isRenderbuffer()) {
      Logger::err("GL: Cannot upload to a multisampled image without texture multisampling");
      return;
    }

    gl::FormatInfo glFormat = gl::lookupFormat(gl, format);
    const DxvkFormatInfo* formatInfo = imageFormatInfo(format);
    VkImageAspectFlags aspect = dstSubresource.aspectMask;

    // Depth aspect of a D24 image: Vulkan puts the 24 bit value in the low bits,
    // GL takes a full 32 bit fixed point depth (GL 4.6 section 8.4.4.2).
    std::vector<uint32_t> converted;
    const char* data = nullptr;

    if (src.storage->mode() == GlBufferStorage::Mode::SystemMemory
     || src.storage->mode() == GlBufferStorage::Mode::Shadowed) {
      gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
      data = reinterpret_cast<const char*>(src.storage->mapPtr(src.offset));
    } else if ((aspect == VK_IMAGE_ASPECT_DEPTH_BIT && isD24(format))
            || (aspect == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT) && format == VK_FORMAT_D24_UNORM_S8_UINT)
            || glFormat.biasedBits) {
      // Needs the CPU for the conversion, pull the data back first
      converted.resize(size_t(src.length / sizeof(uint32_t)) + 1);
      gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
      readBuffer(src, 0, src.length, converted.data());
      data = reinterpret_cast<const char*>(converted.data());
    } else {
      gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, src.storage->glName());
      data = reinterpret_cast<const char*>(uintptr_t(src.offset));
    }

    ::glBindTexture(texture->target(), texture->name());
    std::memset(m_applied.textures, 0, sizeof(m_applied.textures));

    GLint level = GLint(dstSubresource.mipLevel);
    bool is3D = texture->target() == GL_TEXTURE_3D;

    // Layers for arrays and cubes, slices for 3D images
    uint32_t count = is3D ? std::max(dstExtent.depth, 1u) : std::max(dstSubresource.layerCount, 1u);

    if (texture->isDecoded() && gl::isDecodableFormat(format)) {
      VkExtent3D blocks = util::computeBlockCount(dstExtent, formatInfo->blockSize);
      VkFormat decoded = gl::decodedFormat(format);
      gl::FormatInfo decodedGl = gl::lookupFormat(gl, decoded);
      size_t texelSize = imageFormatInfo(decoded)->elementSize;
      size_t dstPitch = blocks.width * 4 * texelSize;

      // Decoding needs the blocks on the CPU
      std::vector<char> blockData;

      if (src.storage->mode() != GlBufferStorage::Mode::SystemMemory
       && src.storage->mode() != GlBufferStorage::Mode::Shadowed) {
        blockData.resize(size_t(src.length));
        gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        readBuffer(src, 0, src.length, blockData.data());
        data = blockData.data();
        ::glBindTexture(texture->target(), texture->name());
      }

      std::vector<char> texels(dstPitch * blocks.height * 4);

      ::glPixelStorei(GL_UNPACK_ROW_LENGTH, GLint(blocks.width * 4));
      ::glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);

      // Keep the blocks themselves for copies and readbacks
      std::vector<char>& shadow = texture->decodedBlocks(dstSubresource.mipLevel);
      VkExtent3D levelBlocks = texture->decodedBlockCount(dstSubresource.mipLevel);
      size_t blockSize = formatInfo->elementSize;
      size_t shadowPitch = levelBlocks.width * blockSize;
      uint32_t bx = uint32_t(dstOffset.x) / formatInfo->blockSize.width;
      uint32_t by = uint32_t(dstOffset.y) / formatInfo->blockSize.height;

      for (uint32_t i = 0; i < count; i++) {
        const char* sliceData = data + i * slicePitch;

        for (uint32_t row = 0; row < blocks.height; row++) {
          std::memcpy(&shadow[((uint32_t(dstOffset.z) + i) * levelBlocks.height + by + row) * shadowPitch + bx * blockSize],
            sliceData + row * rowPitch, blocks.width * blockSize);
        }

        gl::decodeBlocks(format, sliceData, size_t(rowPitch),
          blocks.width, blocks.height, texels.data(), dstPitch);

        gl.glTexSubImage3D(GL_TEXTURE_3D, level, dstOffset.x, dstOffset.y, dstOffset.z + GLint(i),
          GLsizei(dstExtent.width), GLsizei(dstExtent.height), 1,
          decodedGl.format, decodedGl.type, texels.data());
      }

      ::glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    } else if (glFormat.compressed) {
      VkExtent3D blocks = util::computeBlockCount(dstExtent, formatInfo->blockSize);
      VkDeviceSize tightPitch = blocks.width * formatInfo->elementSize;

      for (uint32_t i = 0; i < count; i++) {
        uint32_t face = dstSubresource.baseArrayLayer + i;
        GLenum target = texture->target() == GL_TEXTURE_CUBE_MAP
          ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + face : texture->target();

        const char* layerData = data + i * slicePitch;

        // Compressed uploads need tight rows without block row length
        // support, so go row by row when the pitch differs. The format
        // must be the one of the texture, which may be the sRGB variant
        // (GL 4.6 section 8.7, CompressedTexSubImage*).
        uint32_t rowsPerCall = rowPitch == tightPitch ? blocks.height : 1u;

        for (uint32_t row = 0; row < blocks.height; row += rowsPerCall) {
          uint32_t rows = std::min(rowsPerCall, blocks.height - row);
          uint32_t y = dstOffset.y + row * formatInfo->blockSize.height;
          uint32_t h = std::min(rows * formatInfo->blockSize.height, dstExtent.height - row * formatInfo->blockSize.height);
          GLsizei size = GLsizei(rows * tightPitch);
          const char* rowData = layerData + row * rowPitch;

          if (target == GL_TEXTURE_2D_ARRAY || target == GL_TEXTURE_CUBE_MAP_ARRAY || target == GL_TEXTURE_3D) {
            GLint z = is3D ? GLint(dstOffset.z + i) : GLint(face);
            gl.glCompressedTexSubImage3D(target, level, dstOffset.x, GLint(y), z,
              GLsizei(dstExtent.width), GLsizei(h), 1, texture->internalFormat(), size, rowData);
          } else {
            gl.glCompressedTexSubImage2D(target, level, dstOffset.x, GLint(y),
              GLsizei(dstExtent.width), GLsizei(h), texture->internalFormat(), size, rowData);
          }
        }
      }
    } else {
      uint32_t texelSize = aspectTexelSize(formatInfo, aspect);
      GLenum fmt = glFormat.format;
      GLenum type = glFormat.type;

      if (aspect == VK_IMAGE_ASPECT_DEPTH_BIT && glFormat.depthStencil) {
        fmt = GL_DEPTH_COMPONENT;

        if (isD24(format)) {
          type = GL_UNSIGNED_INT;

          // Scale the 24 bit values up to 32 bit fixed point
          if (!converted.empty() || data) {
            if (converted.empty()) {
              VkDeviceSize texels = (count - 1) * slicePitch / 4 + (dstExtent.height - 1) * rowPitch / 4 + dstExtent.width;
              converted.assign(reinterpret_cast<const uint32_t*>(data), reinterpret_cast<const uint32_t*>(data) + texels);
            }

            for (auto& v : converted) {
              uint32_t d = v & 0xFFFFFFu;
              v = (d << 8) | (d >> 16);
            }

            data = reinterpret_cast<const char*>(converted.data());
          }
        } else if (type == GL_FLOAT_32_UNSIGNED_INT_24_8_REV) {
          type = GL_FLOAT;
        }
      } else if (aspect == VK_IMAGE_ASPECT_STENCIL_BIT) {
        fmt = GL_STENCIL_INDEX;
        type = GL_UNSIGNED_BYTE;
      } else if (format == VK_FORMAT_D24_UNORM_S8_UINT) {
        // Packed like DXGI with stencil on top, GL wants depth on top
        VkDeviceSize texels = (count - 1) * slicePitch / 4 + (dstExtent.height - 1) * rowPitch / 4 + dstExtent.width;

        if (converted.empty())
          converted.assign(reinterpret_cast<const uint32_t*>(data), reinterpret_cast<const uint32_t*>(data) + texels);

        for (auto& v : converted)
          v = (v << 8) | (v >> 24);

        data = reinterpret_cast<const char*>(converted.data());
        fmt = GL_DEPTH_STENCIL;
        type = GL_UNSIGNED_INT_24_8;
      } else if (glFormat.biasedBits) {
        VkDeviceSize size = (count - 1) * slicePitch + (dstExtent.height - 1) * rowPitch + dstExtent.width * texelSize;
        std::vector<char> biased(data, data + size);

        gl::flipSignBits(glFormat.biasedBits, true, biased.data(), size_t(size * 8 / glFormat.biasedBits));

        converted.resize(size_t(size / sizeof(uint32_t)) + 1);
        std::memcpy(converted.data(), biased.data(), size_t(size));
        data = reinterpret_cast<const char*>(converted.data());
      }

      // GL pitches count whole texels and rows, D3D pitches are any
      // byte count. Go slice by slice or row by row when they differ.
      bool rowsFit = rowPitch % texelSize == 0;
      bool slicesFit = rowsFit && slicePitch % std::max<VkDeviceSize>(rowPitch, 1) == 0;
      uint32_t rowsPerCall = rowsFit ? dstExtent.height : 1u;

      ::glPixelStorei(GL_UNPACK_ROW_LENGTH, rowsFit ? GLint(rowPitch / texelSize) : 0);
      ::glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, slicesFit ? GLint(slicePitch / std::max<VkDeviceSize>(rowPitch, 1)) : 0);

      if (is3D && slicesFit) {
        // One call covers every slice through the image height setting
        gl.glTexSubImage3D(GL_TEXTURE_3D, level, dstOffset.x, dstOffset.y, dstOffset.z,
          GLsizei(dstExtent.width), GLsizei(dstExtent.height), GLsizei(count),
          fmt, type, data);
      } else {
        for (uint32_t i = 0; i < count; i++) {
          uint32_t face = dstSubresource.baseArrayLayer + i;

          for (uint32_t row = 0; row < dstExtent.height; row += rowsPerCall) {
            const char* rowData = data + i * slicePitch + row * rowPitch;
            GLint y = dstOffset.y + GLint(row);
            GLsizei h = GLsizei(std::min(rowsPerCall, dstExtent.height - row));

            switch (texture->target()) {
              case GL_TEXTURE_2D:
                ::glTexSubImage2D(GL_TEXTURE_2D, level, dstOffset.x, y,
                  GLsizei(dstExtent.width), h, fmt, type, rowData);
                break;

              case GL_TEXTURE_CUBE_MAP:
                ::glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, level, dstOffset.x, y,
                  GLsizei(dstExtent.width), h, fmt, type, rowData);
                break;

              case GL_TEXTURE_2D_ARRAY:
              case GL_TEXTURE_CUBE_MAP_ARRAY:
                gl.glTexSubImage3D(texture->target(), level, dstOffset.x, y, GLint(face),
                  GLsizei(dstExtent.width), h, 1, fmt, type, rowData);
                break;

              case GL_TEXTURE_3D:
                gl.glTexSubImage3D(GL_TEXTURE_3D, level, dstOffset.x, y, dstOffset.z + GLint(i),
                  GLsizei(dstExtent.width), h, 1, fmt, type, rowData);
                break;
            }
          }
        }
      }

      ::glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
      ::glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
    }

    gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
  }


  void GlState::copyImageToBuffer(
    const GlBufferRange&      dst,
          VkDeviceSize        rowPitch,
          VkDeviceSize        slicePitch,
          DxvkImage*          srcImage,
          VkImageSubresourceLayers srcSubresource,
          VkOffset3D          srcOffset,
          VkExtent3D          srcExtent,
          VkFormat            format) {
    flushXfb();
    discardXfbCounters(dst);

    gl::FormatInfo glFormat = gl::lookupFormat(gl, format);
    const DxvkFormatInfo* formatInfo = imageFormatInfo(format);
    GlTexture* texture = srcImage->glTexture();
    VkImageAspectFlags aspect = srcSubresource.aspectMask;

    bool is3D = texture->target() == GL_TEXTURE_3D;
    uint32_t count = is3D ? std::max(srcExtent.depth, 1u) : std::max(srcSubresource.layerCount, 1u);

    bool clientMemory = dst.storage->mode() == GlBufferStorage::Mode::SystemMemory
                     || dst.storage->mode() == GlBufferStorage::Mode::Shadowed;

    if (texture->isDecoded()) {
      // Return the blocks that went in, GL only has the decoded texels
      const std::vector<char>& shadow = texture->decodedBlocks(srcSubresource.mipLevel);
      VkExtent3D levelBlocks = texture->decodedBlockCount(srcSubresource.mipLevel);
      VkExtent3D blocks = util::computeBlockCount(srcExtent, formatInfo->blockSize);
      size_t blockSize = formatInfo->elementSize;
      size_t shadowPitch = levelBlocks.width * blockSize;
      uint32_t bx = uint32_t(srcOffset.x) / formatInfo->blockSize.width;
      uint32_t by = uint32_t(srcOffset.y) / formatInfo->blockSize.height;

      std::vector<char> out(size_t((count - 1) * slicePitch + (blocks.height - 1) * rowPitch + blocks.width * blockSize));

      for (uint32_t i = 0; i < count; i++) {
        for (uint32_t row = 0; row < blocks.height; row++) {
          std::memcpy(&out[i * slicePitch + row * rowPitch],
            &shadow[((uint32_t(srcOffset.z) + i) * levelBlocks.height + by + row) * shadowPitch + bx * blockSize],
            blocks.width * blockSize);
        }
      }

      if (clientMemory) {
        std::memcpy(dst.storage->mapPtr(dst.offset), out.data(), out.size());
      } else {
        GLenum target = GlBufferStorage::transferTarget(gl);
        gl.glBindBuffer(target, dst.storage->glName());
        gl.glBufferSubData(target, GLintptr(dst.offset), GLsizeiptr(out.size()), out.data());
      }
      return;
    }

    // Compressed data, D24 depth and biased signed data need work on
    // the CPU, which goes through scratch memory. Everything else is
    // read in place, into client memory or straight into the buffer.
    bool d24 = aspect == VK_IMAGE_ASPECT_DEPTH_BIT && isD24(format);
    bool d24s8 = aspect == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)
              && format == VK_FORMAT_D24_UNORM_S8_UINT;
    bool scratch = glFormat.compressed || d24 || d24s8 || glFormat.biasedBits;

    VkDeviceSize totalSize = (count - 1) * slicePitch
      + (util::computeBlockCount(srcExtent, formatInfo->blockSize).height - 1) * rowPitch
      + util::computeBlockCount(srcExtent, formatInfo->blockSize).width * aspectTexelSize(formatInfo, aspect);

    std::vector<char> temp;
    char* out = nullptr;

    if (scratch) {
      temp.resize(size_t(totalSize));
      out = temp.data();
      gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    } else if (clientMemory) {
      out = reinterpret_cast<char*>(dst.storage->mapPtr(dst.offset));
      gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    } else {
      out = reinterpret_cast<char*>(uintptr_t(dst.offset));
      gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, dst.storage->glName());
    }

    if (glFormat.compressed) {
      // No sub image readback before GL 4.5, read whole levels and
      // copy the requested block rectangle out of them.
      VkExtent3D levelExtent = srcImage->mipLevelExtent(srcSubresource.mipLevel);
      VkExtent3D levelBlocks = util::computeBlockCount(levelExtent, formatInfo->blockSize);
      VkExtent3D regionBlocks = util::computeBlockCount(srcExtent, formatInfo->blockSize);
      VkDeviceSize levelPitch = levelBlocks.width * formatInfo->elementSize;
      VkDeviceSize levelSlice = levelPitch * levelBlocks.height;

      uint32_t bx = uint32_t(srcOffset.x) / formatInfo->blockSize.width;
      uint32_t by = uint32_t(srcOffset.y) / formatInfo->blockSize.height;

      ::glBindTexture(texture->target(), texture->name());
      std::memset(m_applied.textures, 0, sizeof(m_applied.textures));

      std::vector<char> level;

      for (uint32_t i = 0; i < count; i++) {
        const char* slice = nullptr;

        if (texture->target() == GL_TEXTURE_CUBE_MAP) {
          level.resize(size_t(levelSlice));
          gl.glGetCompressedTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X + srcSubresource.baseArrayLayer + i,
            GLint(srcSubresource.mipLevel), level.data());
          slice = level.data();
        } else {
          // Arrays and 3D images come back with every layer or slice
          if (level.empty()) {
            uint32_t layers = is3D ? levelBlocks.depth : srcImage->info().numLayers;
            level.resize(size_t(levelSlice * layers));
            gl.glGetCompressedTexImage(texture->target(), GLint(srcSubresource.mipLevel), level.data());
          }

          uint32_t index = is3D ? uint32_t(srcOffset.z) + i : srcSubresource.baseArrayLayer + i;
          slice = level.data() + index * levelSlice;
        }

        for (uint32_t row = 0; row < regionBlocks.height; row++) {
          std::memcpy(out + i * slicePitch + row * rowPitch,
            slice + (by + row) * levelPitch + bx * formatInfo->elementSize,
            size_t(regionBlocks.width * formatInfo->elementSize));
        }
      }
    } else {
      GLenum attachment = (aspect & VK_IMAGE_ASPECT_COLOR_BIT)
        ? GL_COLOR_ATTACHMENT0 : getAttachmentPoint(srcImage->formatInfo());

      GLenum fmt = glFormat.format;
      GLenum type = glFormat.type;

      if (aspect == VK_IMAGE_ASPECT_DEPTH_BIT) {
        fmt = GL_DEPTH_COMPONENT;

        if (d24)
          type = GL_UNSIGNED_INT;
        else if (type == GL_FLOAT_32_UNSIGNED_INT_24_8_REV)
          type = GL_FLOAT;
      } else if (aspect == VK_IMAGE_ASPECT_STENCIL_BIT) {
        fmt = GL_STENCIL_INDEX;
        type = GL_UNSIGNED_BYTE;
      }

      bindScratchFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
      ::glPixelStorei(GL_PACK_ROW_LENGTH, GLint(rowPitch / aspectTexelSize(formatInfo, aspect)));

      for (uint32_t i = 0; i < count; i++) {
        uint32_t layer = is3D ? uint32_t(srcOffset.z) + i : srcSubresource.baseArrayLayer + i;
        attachSubresource(GL_READ_FRAMEBUFFER, attachment, srcImage, srcSubresource.mipLevel, layer);

        if (attachment == GL_COLOR_ATTACHMENT0)
          ::glReadBuffer(GL_COLOR_ATTACHMENT0);

        ::glReadPixels(srcOffset.x, srcOffset.y, GLsizei(srcExtent.width), GLsizei(srcExtent.height),
          fmt, type, out + i * slicePitch);
      }

      ::glPixelStorei(GL_PACK_ROW_LENGTH, 0);

      // Vulkan keeps the 24 bit depth value in the low bits (X8_D24),
      // and packed D24S8 has stencil on top like DXGI. GL puts depth
      // in the top 24 bits of UNSIGNED_INT_24_8 (GL 4.6 table 8.8).
      if (d24 || d24s8) {
        for (uint32_t i = 0; i < count; i++) {
          for (uint32_t y = 0; y < srcExtent.height; y++) {
            auto row = reinterpret_cast<uint32_t*>(out + i * slicePitch + y * rowPitch);

            for (uint32_t x = 0; x < srcExtent.width; x++)
              row[x] = d24s8 ? (row[x] >> 8) | (row[x] << 24) : row[x] >> 8;
          }
        }
      }

      if (glFormat.biasedBits)
        gl::flipSignBits(glFormat.biasedBits, false, out, size_t(totalSize * 8 / glFormat.biasedBits));
    }

    gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

    if (scratch) {
      if (clientMemory) {
        std::memcpy(dst.storage->mapPtr(dst.offset), temp.data(), temp.size());
      } else {
        GLenum target = GlBufferStorage::transferTarget(gl);
        gl.glBindBuffer(target, dst.storage->glName());
        gl.glBufferSubData(target, GLintptr(dst.offset), GLsizeiptr(temp.size()), temp.data());
      }
    }

    if (dst.storage->mode() == GlBufferStorage::Mode::Shadowed)
      dst.storage->prepareRead(dst.offset, dst.length);
  }


  void GlState::copyBuffer(
    const GlBufferRange&      dst,
    const GlBufferRange&      src) {
    flushXfb();
    resolveXfbCounters(src);
    discardXfbCounters(dst);

    VkDeviceSize size = std::min(dst.length, src.length);

    if (!size)
      return;

    auto srcMode = src.storage->mode();
    auto dstMode = dst.storage->mode();

    bool srcClient = srcMode == GlBufferStorage::Mode::SystemMemory || srcMode == GlBufferStorage::Mode::Shadowed;
    bool dstClient = dstMode == GlBufferStorage::Mode::SystemMemory;

    if (srcClient && dstClient) {
      std::memcpy(dst.storage->mapPtr(dst.offset), src.storage->mapPtr(src.offset), size_t(size));
    } else if (srcClient) {
      if (dstMode == GlBufferStorage::Mode::Shadowed)
        std::memcpy(dst.storage->mapPtr(dst.offset), src.storage->mapPtr(src.offset), size_t(size));

      gl.glBindBuffer(GL_COPY_WRITE_BUFFER, dst.storage->glName());
      gl.glBufferSubData(GL_COPY_WRITE_BUFFER, GLintptr(dst.offset), GLsizeiptr(size), src.storage->mapPtr(src.offset));
    } else if (dstClient) {
      gl.glBindBuffer(GL_COPY_READ_BUFFER, src.storage->glName());
      gl.glGetBufferSubData(GL_COPY_READ_BUFFER, GLintptr(src.offset), GLsizeiptr(size), dst.storage->mapPtr(dst.offset));
    } else if (gl.glCopyBufferSubData) {
      gl.glBindBuffer(GL_COPY_READ_BUFFER, src.storage->glName());
      gl.glBindBuffer(GL_COPY_WRITE_BUFFER, dst.storage->glName());
      gl.glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER,
        GLintptr(src.offset), GLintptr(dst.offset), GLsizeiptr(size));

      if (dstMode == GlBufferStorage::Mode::Shadowed)
        dst.storage->finishWrite(dst.offset, size);
    } else {
      std::vector<char> temp(static_cast<size_t>(size));
      gl.glBindBuffer(GL_ARRAY_BUFFER, src.storage->glName());
      gl.glGetBufferSubData(GL_ARRAY_BUFFER, GLintptr(src.offset), GLsizeiptr(size), temp.data());
      gl.glBindBuffer(GL_ARRAY_BUFFER, dst.storage->glName());
      gl.glBufferSubData(GL_ARRAY_BUFFER, GLintptr(dst.offset), GLsizeiptr(size), temp.data());
      m_applied.arrayBuffer = ~0u;
    }
  }


  void GlState::updateBuffer(
    const GlBufferRange&      dst,
    const void*               data) {
    flushXfb();
    discardXfbCounters(dst);

    auto mode = dst.storage->mode();

    if (mode == GlBufferStorage::Mode::SystemMemory || mode == GlBufferStorage::Mode::Shadowed)
      std::memcpy(dst.storage->mapPtr(dst.offset), data, size_t(dst.length));

    if (mode == GlBufferStorage::Mode::SystemMemory)
      return;

    // Writing the persistent mapping here would race with draws that
    // are queued but not executed yet. vkCmdUpdateBuffer is ordered
    // on the GPU, and so is glBufferSubData. The storage is created
    // with GL_DYNAMIC_STORAGE_BIT for this.
    GLenum target = GlBufferStorage::transferTarget(gl);
    gl.glBindBuffer(target, dst.storage->glName());
    gl.glBufferSubData(target, GLintptr(dst.offset), GLsizeiptr(dst.length), data);
  }


  void GlState::generateMipmaps(DxvkImageView* view) {
    flushXfb();

    GlTexture* texture = view->image()->glTexture();

    if (texture->isRenderbuffer())
      return;

    gl.glActiveTexture(GL_TEXTURE0);
    GLenum target = view->bindTexture(gl);
    m_applied.textures[0] = 0;

    if (target)
      gl.glGenerateMipmap(target);
  }


  void GlState::textureBarrier() {
    if (gl.features.textureBarrier)
      gl.glTextureBarrier();
  }


  std::vector<DxvkGpuQuery*>* GlState::activeQueryList(DxvkGpuQuery* query) {
    switch (query->type()) {
      case VK_QUERY_TYPE_OCCLUSION:                     return &m_activeQueries;
      case VK_QUERY_TYPE_PIPELINE_STATISTICS:           return &m_activeStats;
      case VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT: return &m_activeXfbQueries;
      default:                                          return nullptr;
    }
  }


  void GlState::beginQuery(DxvkGpuQuery* query, uint64_t revision) {
    flushXfb();

    auto list = activeQueryList(query);

    if (list) {
      for (auto active : *list)
        active->suspendGl();

      list->push_back(query);
    }

    query->beginGl(revision);
  }


  void GlState::endQuery(DxvkGpuQuery* query, uint64_t revision) {
    flushXfb();

    query->endGl(revision);

    auto list = activeQueryList(query);

    if (list) {
      auto entry = std::find(list->begin(), list->end(), query);

      if (entry != list->end())
        list->erase(entry);

      // GL only allows one active query per target
      if (!list->empty())
        list->back()->resumeGl();
    }
  }


  GlProgram* GlState::getBuiltinProgram(const char* vs, const char* fs) {
    return m_programs.createBuiltin(vs, fs);
  }


  void GlState::drawHud(
    const void*               vertexData,
          size_t              vertexCount,
          DxvkImageView*      fontView,
          VkExtent2D          surfaceSize,
          bool                textured) {
    flushXfb();

    bool legacy = gl.mode == gl::Mode::Legacy;
    uint32_t index = textured ? 1 : 0;

    if (!m_hudProgram[index]) {
      m_hudProgram[index] = getBuiltinProgram(
        legacy ? HudVertexShader120 : HudVertexShader330,
        textured ? (legacy ? HudTextShader120 : HudTextShader330)
                 : (legacy ? HudColorShader120 : HudColorShader330));

      if (m_hudProgram[index]->valid) {
        gl.glUseProgram(m_hudProgram[index]->id);
        gl.glUniform1i(gl.glGetUniformLocation(m_hudProgram[index]->id, "font"), 0);
      }
    }

    GlProgram* program = m_hudProgram[index];

    if (!program->valid || !vertexCount)
      return;

    prepareDraw(0, 0);

    gl.glUseProgram(program->id);
    m_applied.program = program->id;
    dirty.set(GlDirtyFlag::Program, GlDirtyFlag::VertexInput);

    GLint scaleLocation = gl.glGetUniformLocation(program->id, "scale");
    gl.glUniform2f(scaleLocation, 1.0f / float(surfaceSize.width), 1.0f / float(surfaceSize.height));

    ::glViewport(0, 0, GLsizei(surfaceSize.width), GLsizei(surfaceSize.height));
    setScissorEnabled(false);
    dirty.set(GlDirtyFlag::Viewport);

    if (textured && fontView) {
      gl.glActiveTexture(GL_TEXTURE0);
      GLenum target = fontView->bindTexture(gl);
      ::glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      ::glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      if (gl.mode == gl::Mode::Main)
        gl.glBindSampler(0, 0);
      m_applied.textures[0] = 0;
      m_applied.samplerObjects[0] = ~0u;
    }

    if (!m_streamBuffer)
      gl.glGenBuffers(1, &m_streamBuffer);

    constexpr GLsizei stride = sizeof(float) * 4 + 4;

    gl.glBindBuffer(GL_ARRAY_BUFFER, m_streamBuffer);
    gl.glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertexCount * stride), vertexData, GL_STREAM_DRAW);
    m_applied.arrayBuffer = m_streamBuffer;

    for (uint32_t i = 0; i < 32; i++) {
      bool want = i < 3;
      bool have = m_applied.enabledAttribs & (1u << i);

      if (want && !have) gl.glEnableVertexAttribArray(i);
      if (!want && have) gl.glDisableVertexAttribArray(i);

      if (gl.features.instancedArrays && want)
        gl.glVertexAttribDivisor(i, 0);
    }

    m_applied.enabledAttribs = 0x7;

    gl.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(0));
    gl.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(8));
    gl.glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, reinterpret_cast<const void*>(16));

    ::glDisable(GL_CULL_FACE);
    ::glDisable(GL_DEPTH_TEST);
    ::glDisable(GL_STENCIL_TEST);
    ::glDisable(GL_COLOR_LOGIC_OP);
    ::glEnable(GL_BLEND);
    gl.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gl.glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    ::glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    ::glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    // Built-in passes are written for the default origin
    if (gl.features.clipControl)
      gl.glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);

    ::glDrawArrays(GL_TRIANGLES, 0, GLsizei(vertexCount));

    if (gl.features.clipControl)
      gl.glClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE);

    setScissorEnabled(true);
    dirty.set(GlDirtyFlag::Rasterizer, GlDirtyFlag::DepthStencil,
      GlDirtyFlag::Blend, GlDirtyFlag::LogicOp);
  }


  void GlState::blitGamma(
          DxvkImageView*      dstView,
          VkRect2D            dstRect,
          DxvkImageView*      srcView,
          VkRect2D            srcRect,
    const uint16_t*           gammaRamp,
          uint32_t            gammaCount,
          uint64_t            gammaRevision) {
    flushXfb();

    DxvkImage* dst = dstView->image().ptr();
    DxvkImage* src = srcView->image().ptr();

    if (!gammaCount) {
      VkImageBlit region;
      region.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, srcView->info().minLevel, srcView->info().minLayer, 1 };
      region.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, dstView->info().minLevel, dstView->info().minLayer, 1 };
      region.srcOffsets[0] = { srcRect.offset.x, srcRect.offset.y, 0 };
      region.srcOffsets[1] = { srcRect.offset.x + int32_t(srcRect.extent.width), srcRect.offset.y + int32_t(srcRect.extent.height), 1 };
      region.dstOffsets[0] = { dstRect.offset.x, dstRect.offset.y, 0 };
      region.dstOffsets[1] = { dstRect.offset.x + int32_t(dstRect.extent.width), dstRect.offset.y + int32_t(dstRect.extent.height), 1 };

      bool scaled = srcRect.extent.width != dstRect.extent.width || srcRect.extent.height != dstRect.extent.height;
      blitImage(dst, src, region, scaled ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
      return;
    }

    bool legacy = gl.mode == gl::Mode::Legacy;

    if (!m_gammaProgram) {
      m_gammaProgram = getBuiltinProgram(
        legacy ? GammaVertexShader120 : GammaVertexShader330,
        legacy ? GammaFragmentShader120 : GammaFragmentShader330);

      if (m_gammaProgram->valid) {
        gl.glUseProgram(m_gammaProgram->id);
        gl.glUniform1i(gl.glGetUniformLocation(m_gammaProgram->id, "src"), 0);
        gl.glUniform1i(gl.glGetUniformLocation(m_gammaProgram->id, "gamma"), 1);
      }
    }

    if (!m_gammaProgram->valid)
      return;

    // One RGBA16 texel per gamma control point.
    gl.glActiveTexture(GL_TEXTURE1);

    if (!m_gammaTexture)
      ::glGenTextures(1, &m_gammaTexture);

    ::glBindTexture(GL_TEXTURE_2D, m_gammaTexture);

    if (m_gammaRevision != gammaRevision) {
      ::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16, GLsizei(gammaCount), 1, 0, GL_RGBA, GL_UNSIGNED_SHORT, gammaRamp);
      ::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      ::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      ::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      ::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      ::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
      ::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
      m_gammaRevision = gammaRevision;
    }

    if (gl.mode == gl::Mode::Main)
      gl.glBindSampler(1, 0);

    gl.glActiveTexture(GL_TEXTURE0);
    GLenum srcTarget = srcView->bindTexture(gl);
    ::glTexParameteri(srcTarget, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    ::glTexParameteri(srcTarget, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (gl.mode == gl::Mode::Main)
      gl.glBindSampler(0, 0);

    m_applied.textures[0] = 0;
    m_applied.textures[1] = 0;
    m_applied.samplerObjects[0] = ~0u;
    m_applied.samplerObjects[1] = ~0u;

    float scale = float(gammaCount - 1) / float(gammaCount);
    float bias  = 0.5f / float(gammaCount);

    gl.glUseProgram(m_gammaProgram->id);
    gl.glUniform1f(gl.glGetUniformLocation(m_gammaProgram->id, "gammaScale"), scale);
    gl.glUniform1f(gl.glGetUniformLocation(m_gammaProgram->id, "gammaBias"), bias);
    m_applied.program = m_gammaProgram->id;

    bindScratchFramebuffer(GL_DRAW_FRAMEBUFFER, m_drawFbo);
    m_applied.fbo = m_drawFbo;
    attachView(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, dstView);
    GLenum buffer = GL_COLOR_ATTACHMENT0;
    gl.glDrawBuffers(1, &buffer);

    ::glViewport(dstRect.offset.x, dstRect.offset.y, GLsizei(dstRect.extent.width), GLsizei(dstRect.extent.height));
    setScissorEnabled(false);

    VkExtent3D srcExtent = srcView->mipLevelExtent(0);
    float u0 = float(srcRect.offset.x) / float(srcExtent.width);
    float v0 = float(srcRect.offset.y) / float(srcExtent.height);
    float u1 = float(srcRect.offset.x + srcRect.extent.width) / float(srcExtent.width);
    float v1 = float(srcRect.offset.y + srcRect.extent.height) / float(srcExtent.height);

    const float quad[6][5] = {
      { -1.0f,  1.0f, u0, v1, 0.0f }, {  1.0f,  1.0f, u1, v1, 0.0f }, { -1.0f, -1.0f, u0, v0, 0.0f },
      { -1.0f, -1.0f, u0, v0, 0.0f }, {  1.0f,  1.0f, u1, v1, 0.0f }, {  1.0f, -1.0f, u1, v0, 0.0f },
    };

    if (!m_streamBuffer)
      gl.glGenBuffers(1, &m_streamBuffer);

    gl.glBindBuffer(GL_ARRAY_BUFFER, m_streamBuffer);
    gl.glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
    m_applied.arrayBuffer = m_streamBuffer;

    for (uint32_t i = 0; i < 32; i++) {
      bool want = i < 2;
      bool have = m_applied.enabledAttribs & (1u << i);
      if (want && !have) gl.glEnableVertexAttribArray(i);
      if (!want && have) gl.glDisableVertexAttribArray(i);
    }

    m_applied.enabledAttribs = 0x3;

    gl.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 20, reinterpret_cast<const void*>(0));
    gl.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 20, reinterpret_cast<const void*>(8));

    ::glDisable(GL_CULL_FACE);
    ::glDisable(GL_DEPTH_TEST);
    ::glDisable(GL_STENCIL_TEST);
    ::glDisable(GL_BLEND);
    ::glDisable(GL_COLOR_LOGIC_OP);
    ::glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    ::glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    if (gl.features.framebufferSrgb && m_applied.srgbWrite) {
      ::glDisable(GL_FRAMEBUFFER_SRGB);
      m_applied.srgbWrite = false;
    }

    if (gl.features.clipControl)
      gl.glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);

    ::glDrawArrays(GL_TRIANGLES, 0, 6);

    if (gl.features.clipControl)
      gl.glClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE);

    setScissorEnabled(true);
    dirty.set(GlDirtyFlag::Framebuffer, GlDirtyFlag::Program, GlDirtyFlag::VertexInput,
      GlDirtyFlag::Viewport, GlDirtyFlag::Rasterizer, GlDirtyFlag::DepthStencil,
      GlDirtyFlag::Blend, GlDirtyFlag::LogicOp);
  }


  void GlState::presentBlit(
          DxvkImageView*      dstView,
          DxvkImageView*      srcView,
          VkRect2D            srcRect) {
    flushXfb();

    if (m_pendingBlit.dst != nullptr)
      resolvePendingBlit();

    m_pendingBlit.dst = dstView;
    m_pendingBlit.src = srcView;
    m_pendingBlit.srcRect = srcRect;
  }


  void GlState::resolvePendingBlit() {
    PendingBlit blit = std::move(m_pendingBlit);
    m_pendingBlit = PendingBlit();

    VkExtent3D extent = blit.dst->mipLevelExtent(0);
    VkRect2D dstRect = { { 0, 0 }, { extent.width, extent.height } };

    blitGamma(blit.dst.ptr(), dstRect, blit.src.ptr(), blit.srcRect, nullptr, 0, 0);
  }


  void GlState::presentTexture(
          GlTexture*          texture,
          uint32_t            width,
          uint32_t            height,
          HWND                window,
          int32_t             swapInterval) {
    flushXfb();

    HDC dc = makeCurrent(window);
    setSwapInterval(swapInterval);

    RECT rect = { };
    ::GetClientRect(window, &rect);

    GLint windowWidth  = rect.right - rect.left;
    GLint windowHeight = rect.bottom - rect.top;

    // Present the back buffer itself if nothing drew over the blit
    VkRect2D srcRect = { { 0, 0 }, { width, height } };

    if (m_pendingBlit.dst != nullptr && m_pendingBlit.dst->image()->glTexture() == texture) {
      DxvkImageView* src = m_pendingBlit.src.ptr();
      srcRect = m_pendingBlit.srcRect;

      bindScratchFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
      attachView(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, src);
      m_pendingBlit = PendingBlit();
    } else {
      bindScratchFramebuffer(GL_READ_FRAMEBUFFER, m_readFbo);
      gl.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture->name(), 0);
    }

    ::glReadBuffer(GL_COLOR_ATTACHMENT0);

    gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    m_applied.fbo = 0;

    setScissorEnabled(false);

    if (gl.features.framebufferSrgb && m_applied.srgbWrite) {
      ::glDisable(GL_FRAMEBUFFER_SRGB);
      m_applied.srgbWrite = false;
    }

    // The default framebuffer is bottom up, our images top down.
    bool scaled = GLint(srcRect.extent.width) != windowWidth || GLint(srcRect.extent.height) != windowHeight;

    gl.glBlitFramebuffer(srcRect.offset.x, srcRect.offset.y,
      srcRect.offset.x + GLint(srcRect.extent.width), srcRect.offset.y + GLint(srcRect.extent.height),
      0, windowHeight, windowWidth, 0,
      GL_COLOR_BUFFER_BIT, scaled ? GL_LINEAR : GL_NEAREST);

    ::SwapBuffers(dc);

    setScissorEnabled(true);
    dirty.set(GlDirtyFlag::Framebuffer, GlDirtyFlag::Viewport);
  }

}

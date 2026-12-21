#include "dxgl_instance.h"

namespace dxvk {

  namespace {

    class GlProbeContext {

    public:

      GlProbeContext(gl::Mode forcedMode) {
        m_prevContext = ::wglGetCurrentContext();
        m_prevDc      = ::wglGetCurrentDC();

        static const char* ClassName = "dxgl_probe_window";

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
          return;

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
          return;

        // Need a legacy context first to get wglCreateContextAttribsARB.
        m_context = ::wglCreateContext(m_dc);

        if (!m_context || !::wglMakeCurrent(m_dc, m_context))
          return;

        if (forcedMode == gl::Mode::Legacy)
          return;

        auto createContextAttribs = reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARBPROC>(
          ::wglGetProcAddress("wglCreateContextAttribsARB"));

        if (!createContextAttribs)
          return;

        // Mesa and others only report the full version on core profiles.
        static const std::array<std::pair<int, int>, 8> versions = {{
          { 4, 6 }, { 4, 5 }, { 4, 4 }, { 4, 3 }, { 4, 2 }, { 4, 1 }, { 4, 0 }, { 3, 3 },
        }};

        for (const auto& v : versions) {
          const int attribs[] = {
            WGL_CONTEXT_MAJOR_VERSION_ARB, v.first,
            WGL_CONTEXT_MINOR_VERSION_ARB, v.second,
            WGL_CONTEXT_PROFILE_MASK_ARB,  WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
            0 };

          HGLRC core = createContextAttribs(m_dc, nullptr, attribs);

          if (core) {
            ::wglMakeCurrent(m_dc, core);
            ::wglDeleteContext(m_context);
            m_context = core;
            break;
          }
        }
      }

      ~GlProbeContext() {
        ::wglMakeCurrent(m_prevDc, m_prevContext);

        if (m_context)
          ::wglDeleteContext(m_context);

        if (m_window) {
          ::ReleaseDC(m_window, m_dc);
          ::DestroyWindow(m_window);
        }
      }

      bool valid() const {
        return m_context && ::wglGetCurrentContext() == m_context;
      }

    private:

      HGLRC m_prevContext = nullptr;
      HDC   m_prevDc      = nullptr;
      HWND  m_window      = nullptr;
      HDC   m_dc          = nullptr;
      HGLRC m_context     = nullptr;

    };

  }


  DxvkInstance::DxvkInstance() {
    Logger::info("Game: " + env::getExeName());
    Logger::info("DXVK-Sarek OpenGL backend");

    m_config = Config::getUserConfig();
    m_config.merge(Config::getAppConfig(env::getExePath()));
    m_config.logOptions();

    probeAdapter();

    m_options = DxvkOptions(m_config);
  }


  DxvkInstance::~DxvkInstance() {

  }


  Rc<DxvkAdapter> DxvkInstance::enumAdapters(uint32_t index) const {
    return index < m_adapters.size() ? m_adapters[index] : nullptr;
  }


  Rc<DxvkAdapter> DxvkInstance::findAdapterByLuid(const void* luid) const {
    return nullptr;
  }


  Rc<DxvkAdapter> DxvkInstance::findAdapterByDeviceId(uint16_t vendorId, uint16_t deviceId) const {
    for (const auto& adapter : m_adapters) {
      const auto& props = adapter->deviceProperties();

      if (props.vendorID == vendorId && props.deviceID == deviceId)
        return adapter;
    }

    return nullptr;
  }


  void DxvkInstance::probeAdapter() {
    // The environment takes precedence over the config file
    std::string modeName = env::getEnvVar("DXVK_SAREK_GL_MODE");

    if (modeName.empty())
      modeName = m_config.getOption<std::string>("dxvk.glMode", "");

    gl::Mode forcedMode = gl::Functions::parseMode(modeName);
    GlProbeContext probe(forcedMode);

    if (!probe.valid()) {
      Logger::err("GL: Failed to create a context");
      return;
    }

    gl::Functions functions;
    functions.load(forcedMode);

    if (functions.mode == gl::Mode::None) {
      Logger::err(str::format("GL: ", functions.renderer, " (", functions.version,
        ") does not meet the requirements of either mode"));
      return;
    }

    Logger::info(str::format("GL: ", functions.renderer, ", ", functions.version,
      ", mode: ", gl::Functions::modeName(functions.mode)));

    if (functions.renderer.find("llvmpipe") != std::string::npos
     || functions.renderer.find("softpipe") != std::string::npos)
      Logger::warn("GL: Software rendering, performance will be very poor");

    applyModeDefaults(functions);

    m_adapters.push_back(new DxvkAdapter(functions));
  }


  void DxvkInstance::applyModeDefaults(const gl::Functions& gl) {
    // dxvk.conf still wins
    Config defaults;

    switch (gl.d3dFeatureLevel()) {
      case 0xb000: defaults.setOption("d3d11.maxFeatureLevel", "11_0"); break;
      case 0xa100: defaults.setOption("d3d11.maxFeatureLevel", "10_1"); break;
      default:     defaults.setOption("d3d11.maxFeatureLevel", "10_0"); break;
    }

    m_config.merge(defaults);
  }

}

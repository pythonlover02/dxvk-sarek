#include "dxgi_factory.h"
#include "dxgi_include.h"

#ifndef DXVK_BACKEND_GL
#include "../loader/loader_backend.h"
#endif

namespace dxvk {

#ifdef DXVK_BACKEND_GL
  Logger Logger::s_instance("dxgi_gl.log");
#else
  Logger Logger::s_instance("dxgi.log");

  static LoaderBackendSelector g_backend("dxgi");

  template<typename T>
  T getGlProc(const char* name) {
    return reinterpret_cast<T>(g_backend.getGlProc(name));
  }
#endif

  HRESULT createDxgiFactory(UINT Flags, REFIID riid, void **ppFactory) {
    try {
      Com<DxgiFactory> factory = new DxgiFactory(Flags);
      HRESULT hr = factory->QueryInterface(riid, ppFactory);

      if (FAILED(hr))
        return hr;

      return S_OK;
    } catch (const DxvkError& e) {
      Logger::err(e.message());
      return E_FAIL;
    }
  }
}

extern "C" {
  DLLEXPORT HRESULT __stdcall CreateDXGIFactory2(UINT Flags, REFIID riid, void **ppFactory) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.useOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&CreateDXGIFactory2)>("CreateDXGIFactory2");
      return proc ? proc(Flags, riid, ppFactory) : DXGI_ERROR_UNSUPPORTED;
    }
#endif

    dxvk::Logger::warn("CreateDXGIFactory2: Ignoring flags");
    return dxvk::createDxgiFactory(Flags, riid, ppFactory);
  }

  DLLEXPORT HRESULT __stdcall CreateDXGIFactory1(REFIID riid, void **ppFactory) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.useOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&CreateDXGIFactory1)>("CreateDXGIFactory1");
      return proc ? proc(riid, ppFactory) : DXGI_ERROR_UNSUPPORTED;
    }
#endif

    return dxvk::createDxgiFactory(0, riid, ppFactory);
  }

  DLLEXPORT HRESULT __stdcall CreateDXGIFactory(REFIID riid, void **ppFactory) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.useOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&CreateDXGIFactory)>("CreateDXGIFactory");
      return proc ? proc(riid, ppFactory) : DXGI_ERROR_UNSUPPORTED;
    }
#endif

    return dxvk::createDxgiFactory(0, riid, ppFactory);
  }

  DLLEXPORT HRESULT __stdcall DXGIDeclareAdapterRemovalSupport() {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&DXGIDeclareAdapterRemovalSupport)>("DXGIDeclareAdapterRemovalSupport");
      return proc ? proc() : S_OK;
    }
#endif

    static bool enabled = false;

    if (std::exchange(enabled, true))
      return DXGI_ERROR_ALREADY_EXISTS;

    dxvk::Logger::warn("DXGIDeclareAdapterRemovalSupport: Stub");
    return S_OK;
  }

  DLLEXPORT HRESULT __stdcall DXGIGetDebugInterface1(UINT Flags, REFIID riid, void **ppDebug) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&DXGIGetDebugInterface1)>("DXGIGetDebugInterface1");
      return proc ? proc(Flags, riid, ppDebug) : E_NOINTERFACE;
    }
#endif

    static bool errorShown = false;

    if (!std::exchange(errorShown, true))
      dxvk::Logger::warn("DXGIGetDebugInterface1: Stub");

    return E_NOINTERFACE;
  }

#ifndef DXVK_BACKEND_GL
  // Lets d3d11 pick the same backend, the two DLLs
  // share adapter and device objects.
  DLLEXPORT uint32_t __stdcall SarekGetLoaderBackend() {
    return uint32_t(dxvk::g_backend.getBackend());
  }
#endif

}

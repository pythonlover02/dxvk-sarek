#include "../dxvk/dxvk_instance.h"

#include "d3d9_interface.h"
#include "d3d9_shader_validator.h"

#include "d3d9_annotation.h"

#ifndef DXVK_BACKEND_GL
#include "../loader/loader_backend.h"
#endif

class D3DFE_PROCESSVERTICES;
using PSGPERRORID = UINT;

namespace dxvk {
#ifdef DXVK_BACKEND_GL
  Logger Logger::s_instance("d3d9_gl.log");
#else
  Logger Logger::s_instance("d3d9.log");

  static LoaderBackendSelector g_backend("d3d9");

  template<typename T, typename Id>
  T getGlProc(Id id) {
    return reinterpret_cast<T>(g_backend.getGlProc(id));
  }
#endif

  D3D9GlobalAnnotationList D3D9GlobalAnnotationList::s_instance;

  HRESULT CreateD3D9(
          bool           Extended,
          IDirect3D9Ex** ppDirect3D9Ex) {
    if (!ppDirect3D9Ex)
      return D3DERR_INVALIDCALL;

    *ppDirect3D9Ex = ref(new D3D9InterfaceEx( Extended ));
    return D3D_OK;
  }
}


extern "C" {

  DLLEXPORT IDirect3D9* __stdcall Direct3DCreate9(UINT nSDKVersion) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.useOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&Direct3DCreate9)>("Direct3DCreate9");
      return proc ? proc(nSDKVersion) : nullptr;
    }
#endif

    IDirect3D9Ex* pDirect3D = nullptr;
    dxvk::CreateD3D9(false, &pDirect3D);

    return pDirect3D;
  }

  DLLEXPORT HRESULT __stdcall Direct3DCreate9Ex(UINT nSDKVersion, IDirect3D9Ex** ppDirect3D9Ex) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.useOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&Direct3DCreate9Ex)>("Direct3DCreate9Ex");
      return proc ? proc(nSDKVersion, ppDirect3D9Ex) : D3DERR_NOTAVAILABLE;
    }
#endif

    return dxvk::CreateD3D9(true, ppDirect3D9Ex);
  }

  DLLEXPORT int __stdcall D3DPERF_BeginEvent(D3DCOLOR col, LPCWSTR wszName) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&D3DPERF_BeginEvent)>("D3DPERF_BeginEvent");
      return proc ? proc(col, wszName) : -1;
    }
#endif

    return dxvk::D3D9GlobalAnnotationList::Instance().BeginEvent(col, wszName);
  }

  DLLEXPORT int __stdcall D3DPERF_EndEvent(void) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&D3DPERF_EndEvent)>("D3DPERF_EndEvent");
      return proc ? proc() : -1;
    }
#endif

    return dxvk::D3D9GlobalAnnotationList::Instance().EndEvent();
  }

  DLLEXPORT void __stdcall D3DPERF_SetMarker(D3DCOLOR col, LPCWSTR wszName) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&D3DPERF_SetMarker)>("D3DPERF_SetMarker");
      if (proc) proc(col, wszName);
      return;
    }
#endif

    dxvk::D3D9GlobalAnnotationList::Instance().SetMarker(col, wszName);
  }

  DLLEXPORT void __stdcall D3DPERF_SetRegion(D3DCOLOR col, LPCWSTR wszName) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&D3DPERF_SetRegion)>("D3DPERF_SetRegion");
      if (proc) proc(col, wszName);
      return;
    }
#endif

    dxvk::D3D9GlobalAnnotationList::Instance().SetRegion(col, wszName);
  }

  DLLEXPORT BOOL __stdcall D3DPERF_QueryRepeatFrame(void) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&D3DPERF_QueryRepeatFrame)>("D3DPERF_QueryRepeatFrame");
      return proc ? proc() : FALSE;
    }
#endif

    return dxvk::D3D9GlobalAnnotationList::Instance().QueryRepeatFrame();
  }

  DLLEXPORT void __stdcall D3DPERF_SetOptions(DWORD dwOptions) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&D3DPERF_SetOptions)>("D3DPERF_SetOptions");
      if (proc) proc(dwOptions);
      return;
    }
#endif

    dxvk::D3D9GlobalAnnotationList::Instance().SetOptions(dwOptions);
  }

  DLLEXPORT DWORD __stdcall D3DPERF_GetStatus(void) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&D3DPERF_GetStatus)>("D3DPERF_GetStatus");
      return proc ? proc() : 0;
    }
#endif

    return dxvk::D3D9GlobalAnnotationList::Instance().GetStatus();
  }


  DLLEXPORT void __stdcall DebugSetMute(void) {
  }

  DLLEXPORT int __stdcall DebugSetLevel(void) {
    return 0;
  }

  // Processor Specific Geometry Pipeline
  // for P3 SIMD/AMD 3DNow.

  DLLEXPORT void __stdcall PSGPError(D3DFE_PROCESSVERTICES* a, PSGPERRORID b, UINT c) {
  }

  DLLEXPORT void __stdcall PSGPSampleTexture(D3DFE_PROCESSVERTICES* a, UINT b, float(*const c)[4], UINT d, float(*const e)[4]) {
  }

  DLLEXPORT dxvk::D3D9ShaderValidator* __stdcall Direct3DShaderValidatorCreate9(void) {
    return ref(new dxvk::D3D9ShaderValidator());
  }

  DLLEXPORT int __stdcall Direct3D9EnableMaximizedWindowedModeShim(UINT a) {
    return 0;
  }

  DLLEXPORT void __stdcall DXVK_RegisterAnnotation(IDXVKUserDefinedAnnotation* annotation) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&DXVK_RegisterAnnotation)>(uint16_t(28257));
      if (proc) proc(annotation);
      return;
    }
#endif

    dxvk::D3D9GlobalAnnotationList::Instance().RegisterAnnotator(annotation);
  }

  DLLEXPORT void __stdcall DXVK_UnRegisterAnnotation(IDXVKUserDefinedAnnotation* annotation) {
#ifndef DXVK_BACKEND_GL
    if (dxvk::g_backend.selectedOpenGL()) {
      static auto proc = dxvk::getGlProc<decltype(&DXVK_UnRegisterAnnotation)>(uint16_t(28258));
      if (proc) proc(annotation);
      return;
    }
#endif

    dxvk::D3D9GlobalAnnotationList::Instance().UnregisterAnnotator(annotation);
  }

  DLLEXPORT void __stdcall Direct3D9ForceHybridEnumeration(UINT uHybrid) {
  }

}

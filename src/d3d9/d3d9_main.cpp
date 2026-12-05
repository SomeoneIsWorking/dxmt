/*
 * d3d9.dll exports, adapted from DXVK (https://github.com/doitsujin/dxvk),
 * src/d3d9/d3d9_main.cpp, at commit ac01fcec0d7d0ecd526694bcf6bbe1dd51f4e7b6.
 *
 * Copyright (c) 2017 Philip Rebohle
 * Copyright (c) 2019 Joshua Ashton
 * Copyright (c) 2019 Robin Kertels
 * Copyright (c) 2023 Jeffrey Ellison
 *
 * Licensed under the zlib/libpng license, see src/util/dxvk.LICENSE.
 *
 * Altered for DXMT: no annotation list (the D3DPERF_* calls are no-ops), no
 * shader validator yet (Direct3DShaderValidatorCreate9 returns null), and the
 * DXVK and D3D9On12 exports are dropped.
 */

#include "d3d9_interface.hpp"
#include "log/log.hpp"

class D3DFE_PROCESSVERTICES;
using PSGPERRORID = UINT;

namespace dxmt {
Logger Logger::s_instance("d3d9.log");
}

extern "C" {

IDirect3D9 *WINAPI
Direct3DCreate9(UINT nSDKVersion) {
  IDirect3D9Ex *pDirect3D = nullptr;
  dxmt::CreateD3D9(false, &pDirect3D);
  return pDirect3D;
}

HRESULT WINAPI
Direct3DCreate9Ex(UINT nSDKVersion, IDirect3D9Ex **ppDirect3D9Ex) {
  return dxmt::CreateD3D9(true, ppDirect3D9Ex);
}

int WINAPI
D3DPERF_BeginEvent(D3DCOLOR col, LPCWSTR wszName) {
  return 0;
}

int WINAPI
D3DPERF_EndEvent(void) {
  return 0;
}

void WINAPI
D3DPERF_SetMarker(D3DCOLOR col, LPCWSTR wszName) {}

void WINAPI
D3DPERF_SetRegion(D3DCOLOR col, LPCWSTR wszName) {}

BOOL WINAPI
D3DPERF_QueryRepeatFrame(void) {
  return FALSE;
}

void WINAPI
D3DPERF_SetOptions(DWORD dwOptions) {}

DWORD WINAPI
D3DPERF_GetStatus(void) {
  return 0;
}

void WINAPI
DebugSetMute(void) {}

int WINAPI
DebugSetLevel(void) {
  return 0;
}

// Processor Specific Geometry Pipeline for P3 SIMD/AMD 3DNow.

void WINAPI
PSGPError(D3DFE_PROCESSVERTICES *a, PSGPERRORID b, UINT c) {}

void WINAPI
PSGPSampleTexture(D3DFE_PROCESSVERTICES *a, UINT b, float (*const c)[4], UINT d, float (*const e)[4]) {}

void *WINAPI
Direct3DShaderValidatorCreate9(void) {
  return nullptr;
}

int WINAPI
Direct3D9EnableMaximizedWindowedModeShim(UINT a) {
  return 0;
}
}

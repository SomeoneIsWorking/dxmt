/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_main.cpp, at commit
 * 4e89ac3885be2362e8a4b5721487e63050b15d38.
 *
 * Copyright (c) 2017 Philip Rebohle
 * Copyright (c) 2019 Joshua Ashton
 * Copyright (c) 2019 Robin Kertels
 * Copyright (c) 2023 Jeffrey Ellison
 *
 * Licensed under the zlib/libpng license, see src/util/dxvk.LICENSE.
 *
 * Altered for DXMT: the dxmt namespace and DXMT's util headers.
 */

#include "d3d8_interface.hpp"

namespace dxmt {

  Logger Logger::s_instance("d3d8.log");

  HRESULT CreateD3D8(IDirect3D8** ppDirect3D8) {
    if (!ppDirect3D8)
      return D3DERR_INVALIDCALL;

    try {
      *ppDirect3D8 = ref(new D3D8Interface());
    } catch (const MTLD3DError& e) {
      Logger::err(e.message());
      *ppDirect3D8 = nullptr;
      return D3DERR_NOTAVAILABLE;
    }

    return D3D_OK;
  }

}

extern "C" {

  DLLEXPORT HRESULT __stdcall ValidatePixelShader(
      const DWORD*     pPixelShader,
      const D3DCAPS8*  pCaps,
      BOOL             ErrorReturn,
      char**           pErrorString) {
    HRESULT res = S_OK;
    std::string errorMessage = "";

    // ValidatePixelShader returns immediately in case of a NULL pPixelShader
    if (unlikely(pPixelShader == nullptr)) {
      dxmt::Logger::warn("D3D8: ValidatePixelShader: Null pPixelShader");
      return E_FAIL;
    } else {
      const uint32_t majorVersion = D3DSHADER_VERSION_MAJOR(pPixelShader[0]);
      const uint32_t minorVersion = D3DSHADER_VERSION_MINOR(pPixelShader[0]);

      if (unlikely(majorVersion != 1 || minorVersion > 4)) {
        errorMessage = dxmt::str::format("D3D8: ValidatePixelShader: Unsupported PS version ",
                                          majorVersion, ".", minorVersion);
        res = E_FAIL;
      } else if (unlikely(pCaps && pPixelShader[0] > pCaps->PixelShaderVersion)) {
        errorMessage = dxmt::str::format("D3D8: ValidatePixelShader: Caps: Unsupported PS version ",
                                          majorVersion, ".", minorVersion);
        res = E_FAIL;
      }
    }

    if (unlikely(res != S_OK)) {
      dxmt::Logger::warn(errorMessage);

      if (!ErrorReturn)
        errorMessage = "";
    }

#ifdef _WIN32
    if (pErrorString != nullptr) {
      const size_t errorMessageSize = errorMessage.size() + 1;
      // Wine tests call HeapFree() on the returned error string,
      // so the expectation is for it to be allocated on the heap.
      *pErrorString = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, errorMessageSize));
      if (*pErrorString)
        memcpy(*pErrorString, errorMessage.c_str(), errorMessageSize);
    }
#endif

    return res;
  }

  DLLEXPORT HRESULT __stdcall ValidateVertexShader(
      const DWORD*     pVertexShader,
      const DWORD*     pVertexDecl,
      const D3DCAPS8*  pCaps,
      BOOL             ErrorReturn,
      char**           pErrorString) {
    HRESULT res = S_OK;
    std::string errorMessage = "";

    if (unlikely(pVertexShader == nullptr)) {
      errorMessage = "D3D8: ValidateVertexShader: Null pVertexShader";
      res = E_FAIL;
    } else {
      const uint32_t majorVersion = D3DSHADER_VERSION_MAJOR(pVertexShader[0]);
      const uint32_t minorVersion = D3DSHADER_VERSION_MINOR(pVertexShader[0]);

      if (unlikely(majorVersion != 1 || minorVersion > 1)) {
        errorMessage = dxmt::str::format("D3D8: ValidateVertexShader: Unsupported VS version ",
                                          majorVersion, ".", minorVersion);
        res = E_FAIL;
      } else if (unlikely(pCaps && pVertexShader[0] > pCaps->VertexShaderVersion)) {
        errorMessage = dxmt::str::format("D3D8: ValidateVertexShader: Caps: Unsupported VS version ",
                                          majorVersion, ".", minorVersion);
        res = E_FAIL;
      }
    }

    if (unlikely(res != S_OK)) {
      dxmt::Logger::warn(errorMessage);

      if (!ErrorReturn)
        errorMessage = "";
    }

#ifdef _WIN32
    if (pErrorString != nullptr) {
      const size_t errorMessageSize = errorMessage.size() + 1;
      // Wine tests call HeapFree() on the returned error string,
      // so the expectation is for it to be allocated on the heap.
      *pErrorString = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, errorMessageSize));
      if (*pErrorString)
        memcpy(*pErrorString, errorMessage.c_str(), errorMessageSize);
    }
#endif

    return res;
  }

  DLLEXPORT void __stdcall DebugSetMute() {}

  DLLEXPORT IDirect3D8* __stdcall Direct3DCreate8(UINT nSDKVersion) {
    IDirect3D8* pDirect3D = nullptr;
    dxmt::CreateD3D8(&pDirect3D);

    return pDirect3D;
  }

}

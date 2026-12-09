/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_swapchain.cpp, at commit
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

#include "d3d8_swapchain.hpp"

namespace dxmt {

  D3D8SwapChain::D3D8SwapChain(
          D3D8Device*                      pDevice,
          D3DPRESENT_PARAMETERS*           pPresentationParameters,
          Com<d3d9::IDirect3DSwapChain9>&& pSwapChain)
    : D3D8SwapChainBase(pDevice, std::move(pSwapChain)) {
    m_backBuffers.resize(pPresentationParameters->BackBufferCount);
  }

  HRESULT STDMETHODCALLTYPE D3D8SwapChain::Present(const RECT *src, const RECT *dst, HWND hWnd, const RGNDATA *dirtyRegion) {
    return GetD3D9()->Present(src, dst, hWnd, dirtyRegion, 0);
  }

  HRESULT STDMETHODCALLTYPE D3D8SwapChain::GetBackBuffer(
      UINT                BackBuffer,
      D3DBACKBUFFER_TYPE  Type,
      IDirect3DSurface8** ppBackBuffer) {
    if (unlikely(ppBackBuffer == nullptr))
      return D3DERR_INVALIDCALL;

    // Same logic as in D3D8Device::GetBackBuffer
    if (BackBuffer >= m_backBuffers.size() || m_backBuffers[BackBuffer] == nullptr) {
      Com<d3d9::IDirect3DSurface9> pSurface9;
      HRESULT res = GetD3D9()->GetBackBuffer(BackBuffer, static_cast<d3d9::D3DBACKBUFFER_TYPE>(Type), &pSurface9);
      if (unlikely(FAILED(res)))
        return res;

      m_backBuffers[BackBuffer] = new D3D8Surface(GetParent(), D3DPOOL_DEFAULT, std::move(pSurface9));
    }

    *ppBackBuffer = m_backBuffers[BackBuffer].ref();

    return D3D_OK;
  }

}

/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_swapchain.h, at commit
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

#pragma once

#include "d3d8_device_child.hpp"
#include "d3d8_surface.hpp"

namespace dxmt {

  using D3D8SwapChainBase = D3D8DeviceChild<d3d9::IDirect3DSwapChain9, IDirect3DSwapChain8>;
  class D3D8SwapChain final : public D3D8SwapChainBase {

  public:

    D3D8SwapChain(
            D3D8Device*                      pDevice,
            D3DPRESENT_PARAMETERS*           pPresentationParameters,
            Com<d3d9::IDirect3DSwapChain9>&& pSwapChain);

    HRESULT STDMETHODCALLTYPE Present(const RECT *src, const RECT *dst, HWND hWnd, const RGNDATA *dirtyRegion) final;

    HRESULT STDMETHODCALLTYPE GetBackBuffer(
        UINT                BackBuffer,
        D3DBACKBUFFER_TYPE  Type,
        IDirect3DSurface8** ppBackBuffer) final;

  private:

    std::vector<Com<D3D8Surface, false>> m_backBuffers;

  };

}

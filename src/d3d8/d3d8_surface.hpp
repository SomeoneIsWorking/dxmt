/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_surface.h, at commit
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

#include "d3d8_include.hpp"
#include "d3d8_subresource.hpp"

namespace dxmt {

  // Note: IDirect3DSurface8 does not actually inherit from IDirect3DResource8,
  // however it does expose serveral of the methods typically found part of
  // IDirect3DResource8, such as Set/Get/FreePrivateData, so model it as such.
  using D3D8SurfaceBase = D3D8Subresource<d3d9::IDirect3DSurface9, IDirect3DSurface8>;
  class D3D8Surface final : public D3D8SurfaceBase {

  public:

    D3D8Surface(
            D3D8Device*                     pDevice,
      const D3DPOOL                         Pool,
            IDirect3DBaseTexture8*          pTexture,
            Com<d3d9::IDirect3DSurface9>&&  pSurface);

    D3D8Surface(
            D3D8Device*                     pDevice,
      const D3DPOOL                         Pool,
            Com<d3d9::IDirect3DSurface9>&&  pSurface);

    HRESULT STDMETHODCALLTYPE GetDesc(D3DSURFACE_DESC* pDesc) final;

    HRESULT STDMETHODCALLTYPE LockRect(
        D3DLOCKED_RECT* pLockedRect,
        CONST RECT*     pRect,
        DWORD           Flags) final;

    HRESULT STDMETHODCALLTYPE UnlockRect() final;

  };

}

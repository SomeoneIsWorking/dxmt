/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_volume.cpp, at commit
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

#include "d3d8_volume.hpp"

#include "d3d8_util.hpp"

namespace dxmt {

  D3D8Volume::D3D8Volume(
          D3D8Device*                   pDevice,
    const D3DPOOL                       Pool,
          IDirect3DVolumeTexture8*      pTexture,
          Com<d3d9::IDirect3DVolume9>&& pVolume)
    : D3D8VolumeBase(pDevice, Pool, std::move(pVolume), pTexture) {
  }

  HRESULT STDMETHODCALLTYPE D3D8Volume::GetDesc(D3DVOLUME_DESC* pDesc) {
    if (unlikely(pDesc == nullptr))
      return D3DERR_INVALIDCALL;

    d3d9::D3DVOLUME_DESC desc;
    HRESULT res = GetD3D9()->GetDesc(&desc);
    if (unlikely(FAILED(res)))
      return res;

    ConvertVolumeDesc8(&desc, pDesc);

    return D3D_OK;
  }

  HRESULT STDMETHODCALLTYPE D3D8Volume::LockBox(D3DLOCKED_BOX* pLockedBox, CONST D3DBOX* pBox, DWORD Flags) {
    return GetD3D9()->LockBox(
      reinterpret_cast<d3d9::D3DLOCKED_BOX*>(pLockedBox),
      reinterpret_cast<const d3d9::D3DBOX*>(pBox),
      Flags
    );
  }

  HRESULT STDMETHODCALLTYPE D3D8Volume::UnlockBox() {
    return GetD3D9()->UnlockBox();
  }

}

/*
 * The interfaces D3D8 reaches the D3D9 core through, adapted from DXVK
 * (https://github.com/doitsujin/dxvk), src/d3d9/d3d9_bridge.h, at commit
 * 4e89ac3885be2362e8a4b5721487e63050b15d38.
 *
 * Copyright (c) 2017 Philip Rebohle
 * Copyright (c) 2019 Joshua Ashton
 * Copyright (c) 2019 Robin Kertels
 * Copyright (c) 2023 Jeffrey Ellison
 *
 * Licensed under the zlib/libpng license, see src/util/dxvk.LICENSE.
 *
 * Altered for DXMT: the interfaces only (the D3D9 side implements them in
 * d3d9_legacy_bridge.hpp), renamed from IDxvk*, with DXVK's IIDs kept, and
 * GetConfig returns DXMT's Config.
 *
 * Include d3d9.h, or d3d8_include.hpp for the d3d9 namespace, before this header.
 */

#pragma once

#include <windows.h>
#include "config/config.hpp"

enum class DxmtD3DCompatibility : uint8_t {
  D3D9Ex,
  D3D8,
};

// The D3D9 device as D3D8 sees it.
MIDL_INTERFACE("D3D0D3D9-42A9-4C1E-AA97-BEEFCAFE2000")
IDxmtLegacyD3DDeviceBridge : public IUnknown {
#ifdef DXMT_D3D9_NAMESPACE
  using IDirect3DSurface9 = d3d9::IDirect3DSurface9;
  using D3DFORMAT = d3d9::D3DFORMAT;
#endif

  // D3D8's CopyRects: null rectangles copy the whole source, null points copy to the same place.
  virtual HRESULT CopyRects(
      IDirect3DSurface9 *pSourceSurface, const RECT *pSourceRectsArray, UINT cRects,
      IDirect3DSurface9 *pDestinationSurface, const POINT *pDestPointsArray
  ) = 0;

  // The D3D9 core can make surfaces of the format.
  virtual bool IsSupportedSurfaceFormat(D3DFORMAT Format) = 0;
};

// The D3D9 object as D3D8 sees it.
MIDL_INTERFACE("D3D0D3D9-A407-773E-18E9-CAFEBEEF3000")
IDxmtLegacyD3DInterfaceBridge : public IUnknown {
  // Turns on the older API's behaviour for this object and the devices it makes.
  virtual void SetD3DCompatibility(DxmtD3DCompatibility d3dCompatibility) const = 0;

  virtual const dxmt::Config *GetConfig() const = 0;
};

#ifndef _MSC_VER
__CRT_UUID_DECL(IDxmtLegacyD3DDeviceBridge, 0xD3D0D3D9, 0x42A9, 0x4C1E, 0xAA, 0x97, 0xBE, 0xEF, 0xCA, 0xFE, 0x20, 0x00);
__CRT_UUID_DECL(IDxmtLegacyD3DInterfaceBridge, 0xD3D0D3D9, 0xA407, 0x773E, 0x18, 0xE9, 0xCA, 0xFE, 0xBE, 0xEF, 0x30, 0x00);
#endif

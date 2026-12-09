#pragma once

#include "d3d9.h"
#include "d3d9_bridge.hpp"

namespace dxmt {

class MTLD3D9Interface;
class MTLD3D9Device;

// IDxmtLegacyD3DInterfaceBridge on an MTLD3D9Interface; its references are the object's.
class MTLD3D9InterfaceBridge final : public IDxmtLegacyD3DInterfaceBridge {
public:
  explicit MTLD3D9InterfaceBridge(MTLD3D9Interface *object) : object_(object) {}

  ULONG STDMETHODCALLTYPE AddRef() override;
  ULONG STDMETHODCALLTYPE Release() override;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  void SetD3DCompatibility(DxmtD3DCompatibility d3dCompatibility) const override;
  const Config *GetConfig() const override;

private:
  MTLD3D9Interface *object_;
};

// IDxmtLegacyD3DDeviceBridge on an MTLD3D9Device; its references are the device's.
class MTLD3D9DeviceBridge final : public IDxmtLegacyD3DDeviceBridge {
public:
  explicit MTLD3D9DeviceBridge(MTLD3D9Device *device) : device_(device) {}

  ULONG STDMETHODCALLTYPE AddRef() override;
  ULONG STDMETHODCALLTYPE Release() override;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  HRESULT CopyRects(
      IDirect3DSurface9 *pSourceSurface, const RECT *pSourceRectsArray, UINT cRects,
      IDirect3DSurface9 *pDestinationSurface, const POINT *pDestPointsArray
  ) override;
  bool IsSupportedSurfaceFormat(D3DFORMAT Format) override;

private:
  MTLD3D9Device *device_;
};

} // namespace dxmt

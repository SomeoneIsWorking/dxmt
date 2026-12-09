#include "d3d9_legacy_bridge.hpp"
#include "d3d9_device.hpp"
#include "d3d9_format.hpp"
#include "d3d9_interface.hpp"
#include "log/log.hpp"

namespace dxmt {

ULONG STDMETHODCALLTYPE
MTLD3D9InterfaceBridge::AddRef() {
  return object_->AddRef();
}

ULONG STDMETHODCALLTYPE
MTLD3D9InterfaceBridge::Release() {
  return object_->Release();
}

HRESULT STDMETHODCALLTYPE
MTLD3D9InterfaceBridge::QueryInterface(REFIID riid, void **ppvObject) {
  return object_->QueryInterface(riid, ppvObject);
}

void
MTLD3D9InterfaceBridge::SetD3DCompatibility(DxmtD3DCompatibility d3dCompatibility) const {
  // D3D9Ex is chosen by Direct3DCreate9Ex, never through the bridge
  if (d3dCompatibility != DxmtD3DCompatibility::D3D8) {
    ERR("d3d9: SetD3DCompatibility: unknown level ", uint32_t(d3dCompatibility));
    return;
  }
  object_->setD3D8();
}

const Config *
MTLD3D9InterfaceBridge::GetConfig() const {
  return &Config::getInstance();
}

ULONG STDMETHODCALLTYPE
MTLD3D9DeviceBridge::AddRef() {
  return device_->AddRef();
}

ULONG STDMETHODCALLTYPE
MTLD3D9DeviceBridge::Release() {
  return device_->Release();
}

HRESULT STDMETHODCALLTYPE
MTLD3D9DeviceBridge::QueryInterface(REFIID riid, void **ppvObject) {
  return device_->QueryInterface(riid, ppvObject);
}

HRESULT
MTLD3D9DeviceBridge::CopyRects(
    IDirect3DSurface9 *pSourceSurface, const RECT *pSourceRectsArray, UINT cRects,
    IDirect3DSurface9 *pDestinationSurface, const POINT *pDestPointsArray
) {
  // D3D8 has already refused null surfaces and a surface copied onto itself.
  return device_->copyRects(
      static_cast<MTLD3D9Surface *>(pSourceSurface), pSourceRectsArray, cRects,
      static_cast<MTLD3D9Surface *>(pDestinationSurface), pDestPointsArray
  );
}

bool
MTLD3D9DeviceBridge::IsSupportedSurfaceFormat(D3DFORMAT Format) {
  D3D9Format format;
  return D3D9QueryFormat(device_->mtlDevice(), Format, format);
}

} // namespace dxmt

#pragma once

#include "Metal.hpp"
#include "com/com_object.hpp"
#include "d3d9.h"
#include "d3d9_legacy_bridge.hpp"

namespace dxmt {

/*
 * IDirect3D9(Ex). Exposes one adapter: the first Metal device.
 */
class MTLD3D9Interface final : public ComObjectWithInitialRef<IDirect3D9Ex> {
public:
  MTLD3D9Interface(bool extended, WMT::Device device);

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  HRESULT STDMETHODCALLTYPE RegisterSoftwareDevice(void *pInitializeFunction) override;
  UINT STDMETHODCALLTYPE GetAdapterCount() override;
  HRESULT STDMETHODCALLTYPE
  GetAdapterIdentifier(UINT Adapter, DWORD Flags, D3DADAPTER_IDENTIFIER9 *pIdentifier) override;
  UINT STDMETHODCALLTYPE GetAdapterModeCount(UINT Adapter, D3DFORMAT Format) override;
  HRESULT STDMETHODCALLTYPE EnumAdapterModes(UINT Adapter, D3DFORMAT Format, UINT Mode, D3DDISPLAYMODE *pMode) override;
  HRESULT STDMETHODCALLTYPE GetAdapterDisplayMode(UINT Adapter, D3DDISPLAYMODE *pMode) override;
  HRESULT STDMETHODCALLTYPE CheckDeviceType(
      UINT Adapter, D3DDEVTYPE DevType, D3DFORMAT AdapterFormat, D3DFORMAT BackBufferFormat, BOOL bWindowed
  ) override;
  HRESULT STDMETHODCALLTYPE CheckDeviceFormat(
      UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, DWORD Usage, D3DRESOURCETYPE RType,
      D3DFORMAT CheckFormat
  ) override;
  HRESULT STDMETHODCALLTYPE CheckDeviceMultiSampleType(
      UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SurfaceFormat, BOOL Windowed,
      D3DMULTISAMPLE_TYPE MultiSampleType, DWORD *pQualityLevels
  ) override;
  HRESULT STDMETHODCALLTYPE CheckDepthStencilMatch(
      UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, D3DFORMAT RenderTargetFormat,
      D3DFORMAT DepthStencilFormat
  ) override;
  HRESULT STDMETHODCALLTYPE CheckDeviceFormatConversion(
      UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SourceFormat, D3DFORMAT TargetFormat
  ) override;
  HRESULT STDMETHODCALLTYPE GetDeviceCaps(UINT Adapter, D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps) override;
  HMONITOR STDMETHODCALLTYPE GetAdapterMonitor(UINT Adapter) override;
  HRESULT STDMETHODCALLTYPE CreateDevice(
      UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow, DWORD BehaviorFlags,
      D3DPRESENT_PARAMETERS *pPresentationParameters, IDirect3DDevice9 **ppReturnedDeviceInterface
  ) override;

  UINT STDMETHODCALLTYPE GetAdapterModeCountEx(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter) override;
  HRESULT STDMETHODCALLTYPE
  EnumAdapterModesEx(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter, UINT Mode, D3DDISPLAYMODEEX *pMode) override;
  HRESULT STDMETHODCALLTYPE
  GetAdapterDisplayModeEx(UINT Adapter, D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) override;
  HRESULT STDMETHODCALLTYPE CreateDeviceEx(
      UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow, DWORD BehaviorFlags,
      D3DPRESENT_PARAMETERS *pPresentationParameters, D3DDISPLAYMODEEX *pFullscreenDisplayMode,
      IDirect3DDevice9Ex **ppReturnedDeviceInterface
  ) override;
  HRESULT STDMETHODCALLTYPE GetAdapterLUID(UINT Adapter, LUID *pLUID) override;

  bool
  extended() const {
    return extended_;
  }

  WMT::Device
  device() const {
    return device_;
  }

  /* fills caps for the one adapter; shared with IDirect3DDevice9::GetDeviceCaps */
  void fillCaps(D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps);

  // D3D8 runs on this object (d3d8.dll asked through the bridge): it and its devices keep D3D8's rules.
  bool
  d3d8() const {
    return d3d8_;
  }

  void
  setD3D8() {
    d3d8_ = true;
  }

private:
  bool extended_;
  bool d3d8_ = false;
  MTLD3D9InterfaceBridge bridge_{this};
  WMT::Reference<WMT::Device> device_;
};

HRESULT CreateD3D9(bool extended, IDirect3D9Ex **ppDirect3D9Ex);

} // namespace dxmt

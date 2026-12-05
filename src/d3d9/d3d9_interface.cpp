#include "d3d9_interface.hpp"
#include "com/com_pointer.hpp"
#include "d3d9_device.hpp"
#include "log/log.hpp"
#include <cstring>

namespace dxmt {

HRESULT
CreateD3D9(bool extended, IDirect3D9Ex **ppDirect3D9Ex) {
  if (!ppDirect3D9Ex)
    return D3DERR_INVALIDCALL;
  *ppDirect3D9Ex = nullptr;

  auto devices = WMT::CopyAllDevices();
  if (!devices || devices.count() == 0) {
    ERR("d3d9: no Metal device");
    return D3DERR_NOTAVAILABLE;
  }
  *ppDirect3D9Ex = new MTLD3D9Interface(extended, devices.object(0));
  return D3D_OK;
}

static bool
IsSupportedDisplayFormat(D3DFORMAT format) {
  return format == D3DFMT_X8R8G8B8;
}

static bool
IsSupportedBackBufferFormat(D3DFORMAT format, bool windowed) {
  return format == D3DFMT_X8R8G8B8 || format == D3DFMT_A8R8G8B8 || (windowed && format == D3DFMT_UNKNOWN);
}

static bool
GetCurrentMode(D3DDISPLAYMODEEX &mode) {
  DEVMODEW devmode = {};
  devmode.dmSize = sizeof(devmode);
  if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &devmode))
    return false;
  mode.Size = sizeof(D3DDISPLAYMODEEX);
  mode.Width = devmode.dmPelsWidth;
  mode.Height = devmode.dmPelsHeight;
  mode.RefreshRate = devmode.dmDisplayFrequency;
  mode.Format = D3DFMT_X8R8G8B8;
  mode.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE;
  return true;
}

MTLD3D9Interface::MTLD3D9Interface(bool extended, WMT::Device device) : extended_(extended), device_(device) {}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::QueryInterface(REFIID riid, void **ppvObject) {
  if (!ppvObject)
    return E_POINTER;
  *ppvObject = nullptr;
  if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3D9) || (extended_ && riid == __uuidof(IDirect3D9Ex))) {
    *ppvObject = ref(this);
    return S_OK;
  }
  return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::RegisterSoftwareDevice(void *pInitializeFunction) {
  return D3DERR_INVALIDCALL;
}

UINT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterCount() {
  return 1;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterIdentifier(UINT Adapter, DWORD Flags, D3DADAPTER_IDENTIFIER9 *pIdentifier) {
  if (Adapter != 0 || !pIdentifier)
    return D3DERR_INVALIDCALL;
  std::memset(pIdentifier, 0, sizeof(*pIdentifier));
  std::strncpy(pIdentifier->Driver, "dxmt", sizeof(pIdentifier->Driver) - 1);
  auto name = device_.name().getUTF8String();
  std::strncpy(pIdentifier->Description, name.c_str(), sizeof(pIdentifier->Description) - 1);
  std::strncpy(pIdentifier->DeviceName, "\\\\.\\DISPLAY1", sizeof(pIdentifier->DeviceName) - 1);
  pIdentifier->DriverVersion.QuadPart = 0x0000000A00000000ull;
  pIdentifier->VendorId = 0x106B; // Apple
  uint64_t registry_id = device_.registryID();
  std::memcpy(&pIdentifier->DeviceIdentifier, &registry_id, sizeof(registry_id));
  pIdentifier->WHQLLevel = 1;
  return D3D_OK;
}

UINT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterModeCount(UINT Adapter, D3DFORMAT Format) {
  if (Adapter != 0 || !IsSupportedDisplayFormat(Format))
    return 0;
  return 1;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::EnumAdapterModes(UINT Adapter, D3DFORMAT Format, UINT Mode, D3DDISPLAYMODE *pMode) {
  if (Adapter != 0 || Mode != 0 || !pMode || !IsSupportedDisplayFormat(Format))
    return D3DERR_INVALIDCALL;
  return GetAdapterDisplayMode(Adapter, pMode);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterDisplayMode(UINT Adapter, D3DDISPLAYMODE *pMode) {
  if (Adapter != 0 || !pMode)
    return D3DERR_INVALIDCALL;
  D3DDISPLAYMODEEX mode;
  if (!GetCurrentMode(mode))
    return D3DERR_NOTAVAILABLE;
  pMode->Width = mode.Width;
  pMode->Height = mode.Height;
  pMode->RefreshRate = mode.RefreshRate;
  pMode->Format = mode.Format;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDeviceType(
    UINT Adapter, D3DDEVTYPE DevType, D3DFORMAT AdapterFormat, D3DFORMAT BackBufferFormat, BOOL bWindowed
) {
  if (Adapter != 0)
    return D3DERR_INVALIDCALL;
  if (!IsSupportedDisplayFormat(AdapterFormat) || !IsSupportedBackBufferFormat(BackBufferFormat, bWindowed))
    return D3DERR_NOTAVAILABLE;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDeviceFormat(
    UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, DWORD Usage, D3DRESOURCETYPE RType,
    D3DFORMAT CheckFormat
) {
  if (Adapter != 0)
    return D3DERR_INVALIDCALL;
  if (RType != D3DRTYPE_SURFACE || (Usage & ~DWORD(D3DUSAGE_RENDERTARGET)))
    return D3DERR_NOTAVAILABLE;
  return (CheckFormat == D3DFMT_X8R8G8B8 || CheckFormat == D3DFMT_A8R8G8B8) ? D3D_OK : D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDeviceMultiSampleType(
    UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SurfaceFormat, BOOL Windowed, D3DMULTISAMPLE_TYPE MultiSampleType,
    DWORD *pQualityLevels
) {
  if (Adapter != 0)
    return D3DERR_INVALIDCALL;
  if (pQualityLevels)
    *pQualityLevels = MultiSampleType == D3DMULTISAMPLE_NONE ? 1 : 0;
  return MultiSampleType == D3DMULTISAMPLE_NONE ? D3D_OK : D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDepthStencilMatch(
    UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, D3DFORMAT RenderTargetFormat,
    D3DFORMAT DepthStencilFormat
) {
  // no depth-stencil surfaces yet
  return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDeviceFormatConversion(
    UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SourceFormat, D3DFORMAT TargetFormat
) {
  return D3DERR_NOTAVAILABLE;
}

void
MTLD3D9Interface::fillCaps(D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps) {
  std::memset(pCaps, 0, sizeof(*pCaps));
  pCaps->DeviceType = DeviceType;
  pCaps->AdapterOrdinal = 0;
  pCaps->Caps2 = D3DCAPS2_CANAUTOGENMIPMAP | D3DCAPS2_DYNAMICTEXTURES | D3DCAPS2_FULLSCREENGAMMA;
  pCaps->Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD | D3DCAPS3_COPY_TO_VIDMEM | D3DCAPS3_COPY_TO_SYSTEMMEM;
  pCaps->PresentationIntervals = D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_ONE;
  pCaps->DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
                   D3DDEVCAPS_TLVERTEXVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_HWRASTERIZATION |
                   D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_DRAWPRIMITIVES2 | D3DDEVCAPS_DRAWPRIMITIVES2EX |
                   D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_PUREDEVICE;
  pCaps->PrimitiveMiscCaps = D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW |
                             D3DPMISCCAPS_COLORWRITEENABLE;
  pCaps->RasterCaps = D3DPRASTERCAPS_SCISSORTEST;
  pCaps->ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_ALPHAGOURAUDBLEND;
  pCaps->MaxTextureWidth = 8192;
  pCaps->MaxTextureHeight = 8192;
  pCaps->MaxVolumeExtent = 2048;
  pCaps->MaxTextureRepeat = 8192;
  pCaps->MaxTextureAspectRatio = 8192;
  pCaps->MaxAnisotropy = 16;
  pCaps->MaxVertexW = 1e10f;
  pCaps->GuardBandLeft = -32768.0f;
  pCaps->GuardBandTop = -32768.0f;
  pCaps->GuardBandRight = 32768.0f;
  pCaps->GuardBandBottom = 32768.0f;
  pCaps->FVFCaps = 8; // texture coordinate sets
  pCaps->MaxTextureBlendStages = 8;
  pCaps->MaxSimultaneousTextures = 8;
  pCaps->MaxActiveLights = 8;
  pCaps->MaxUserClipPlanes = 6;
  pCaps->MaxVertexBlendMatrices = 4;
  pCaps->MaxPointSize = 256.0f;
  pCaps->MaxPrimitiveCount = 0x00FFFFFF;
  pCaps->MaxVertexIndex = 0x00FFFFFF;
  pCaps->MaxStreams = 16;
  pCaps->MaxStreamStride = 508;
  // No shader support yet: report shader model 0 until the SM1-3 conversion lands.
  pCaps->VertexShaderVersion = D3DVS_VERSION(0, 0);
  pCaps->PixelShaderVersion = D3DPS_VERSION(0, 0);
  pCaps->MaxVertexShaderConst = 0;
  pCaps->PixelShader1xMaxValue = 0.0f;
  pCaps->NumSimultaneousRTs = 1;
  pCaps->MasterAdapterOrdinal = 0;
  pCaps->AdapterOrdinalInGroup = 0;
  pCaps->NumberOfAdaptersInGroup = 1;
  pCaps->DeclTypes = 0;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetDeviceCaps(UINT Adapter, D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps) {
  if (Adapter != 0 || !pCaps)
    return D3DERR_INVALIDCALL;
  fillCaps(DeviceType, pCaps);
  return D3D_OK;
}

HMONITOR STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterMonitor(UINT Adapter) {
  if (Adapter != 0)
    return nullptr;
  POINT origin = {0, 0};
  return MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CreateDevice(
    UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow, DWORD BehaviorFlags,
    D3DPRESENT_PARAMETERS *pPresentationParameters, IDirect3DDevice9 **ppReturnedDeviceInterface
) {
  IDirect3DDevice9Ex *device = nullptr;
  if (!ppReturnedDeviceInterface)
    return D3DERR_INVALIDCALL;
  *ppReturnedDeviceInterface = nullptr;
  HRESULT hr = CreateDeviceEx(Adapter, DeviceType, hFocusWindow, BehaviorFlags, pPresentationParameters, nullptr, &device);
  *ppReturnedDeviceInterface = device;
  return hr;
}

UINT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterModeCountEx(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter) {
  if (Adapter != 0 || !pFilter || !IsSupportedDisplayFormat(pFilter->Format))
    return 0;
  return 1;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::EnumAdapterModesEx(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter, UINT Mode, D3DDISPLAYMODEEX *pMode) {
  if (Adapter != 0 || Mode != 0 || !pFilter || !IsSupportedDisplayFormat(pFilter->Format))
    return D3DERR_INVALIDCALL;
  return GetAdapterDisplayModeEx(Adapter, pMode, nullptr);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterDisplayModeEx(UINT Adapter, D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) {
  if (Adapter != 0 || !pMode)
    return D3DERR_INVALIDCALL;
  if (!GetCurrentMode(*pMode))
    return D3DERR_NOTAVAILABLE;
  if (pRotation)
    *pRotation = D3DDISPLAYROTATION_IDENTITY;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CreateDeviceEx(
    UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow, DWORD BehaviorFlags,
    D3DPRESENT_PARAMETERS *pPresentationParameters, D3DDISPLAYMODEEX *pFullscreenDisplayMode,
    IDirect3DDevice9Ex **ppReturnedDeviceInterface
) {
  if (!ppReturnedDeviceInterface || !pPresentationParameters || Adapter != 0)
    return D3DERR_INVALIDCALL;
  *ppReturnedDeviceInterface = nullptr;

  if (!pPresentationParameters->Windowed) {
    ERR("d3d9: fullscreen devices aren't supported yet");
    return D3DERR_NOTAVAILABLE;
  }
  if (!IsSupportedBackBufferFormat(pPresentationParameters->BackBufferFormat, true)) {
    ERR("d3d9: unsupported back buffer format ", pPresentationParameters->BackBufferFormat);
    return D3DERR_NOTAVAILABLE;
  }
  if (pPresentationParameters->EnableAutoDepthStencil)
    WARN("d3d9: EnableAutoDepthStencil is ignored, depth-stencil surfaces aren't supported yet");

  auto device = new MTLD3D9Device(this, DeviceType, hFocusWindow, BehaviorFlags, extended_);
  HRESULT hr = device->initialize(*pPresentationParameters);
  if (FAILED(hr)) {
    device->Release();
    return hr;
  }
  // the device fills in defaulted parameters (zero size, unknown format)
  D3DPRESENT_PARAMETERS actual;
  IDirect3DSwapChain9 *swapchain = nullptr;
  if (SUCCEEDED(device->GetSwapChain(0, &swapchain))) {
    if (SUCCEEDED(swapchain->GetPresentParameters(&actual)))
      *pPresentationParameters = actual;
    swapchain->Release();
  }
  *ppReturnedDeviceInterface = device;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterLUID(UINT Adapter, LUID *pLUID) {
  if (Adapter != 0 || !pLUID)
    return D3DERR_INVALIDCALL;
  uint64_t registry_id = device_.registryID();
  pLUID->LowPart = DWORD(registry_id);
  pLUID->HighPart = LONG(registry_id >> 32);
  return D3D_OK;
}

} // namespace dxmt

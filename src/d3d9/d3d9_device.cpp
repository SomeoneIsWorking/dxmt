#include "d3d9_device.hpp"
#include "dxmt_context.hpp"
#include <algorithm>
#include <cstring>

namespace dxmt {

IDirect3DDevice9Ex *
D3D9DeviceAsInterface(MTLD3D9Device *device) {
  return device;
}

MTLD3D9Device::MTLD3D9Device(
    MTLD3D9Interface *parent, D3DDEVTYPE device_type, HWND focus_window, DWORD behavior_flags, bool extended
) :
    parent_(parent),
    device_type_(device_type),
    focus_window_(focus_window),
    behavior_flags_(behavior_flags),
    extended_(extended),
    d3d8_(parent->d3d8()) {
  dxmt_device_ = CreateDXMTDevice({.device = parent->device()});
  stream_ = std::make_unique<D3D9CommandStream>(dxmt_device_->device(), dxmt_device_->queue());
  renderer_ = std::make_unique<D3D9Renderer>(this);
  palettes_.resize(1);
  for (auto &entry : palettes_[0])
    entry = {0xff, 0xff, 0xff, 0xff};
}

MTLD3D9Device::~MTLD3D9Device() {
  waitIdle();
  recording_ = nullptr;
  state_ = {};
  render_target_ = nullptr;
  depth_stencil_ = nullptr;
  auto_depth_stencil_ = nullptr;
  fvf_declarations_.clear();
  swapchain_ = nullptr;
}

HRESULT
MTLD3D9Device::initialize(const D3DPRESENT_PARAMETERS &params) {
  HWND window = params.hDeviceWindow ? params.hDeviceWindow : focus_window_;
  if (!window) {
    ERR("d3d9: no device window");
    return D3DERR_INVALIDCALL;
  }

  HRESULT display_hr = display_.apply(window, params);
  if (FAILED(display_hr))
    return display_hr;

  auto swapchain = new MTLD3D9SwapChain(this, window, params);
  swapchain_ = swapchain;
  if (!swapchain->initialize()) {
    swapchain_ = nullptr;
    return D3DERR_NOTAVAILABLE;
  }

  auto &pp = swapchain->presentParameters();
  if (pp.EnableAutoDepthStencil) {
    MTLD3D9Surface *depth = nullptr;
    HRESULT hr = D3D9CreateSurface(
        this, pp.BackBufferWidth, pp.BackBufferHeight, pp.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL,
        D3DPOOL_DEFAULT, &depth
    );
    if (FAILED(hr)) {
      ERR("d3d9: unsupported auto depth-stencil format ", pp.AutoDepthStencilFormat);
      return hr;
    }
    auto_depth_stencil_ = depth;
    depth->Release();
  }
  resetState();
  return D3D_OK;
}

void
MTLD3D9Device::resetState() {
  auto &pp = swapchain_->presentParameters();
  state_.reset(pp.EnableAutoDepthStencil, {0, 0, pp.BackBufferWidth, pp.BackBufferHeight, 0.0f, 1.0f}, d3d8_);
  render_target_ = swapchain_->backBuffer();
  depth_stencil_ = auto_depth_stencil_;
  recording_ = nullptr;
  in_scene_ = false;
}

void
MTLD3D9Device::waitIdle() {
  stream_->waitIdle();
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::QueryInterface(REFIID riid, void **ppvObject) {
  if (!ppvObject)
    return E_POINTER;
  *ppvObject = nullptr;
  if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DDevice9) ||
      (extended_ && riid == __uuidof(IDirect3DDevice9Ex))) {
    *ppvObject = ref(this);
    return S_OK;
  }
  if (riid == __uuidof(IDxmtLegacyD3DDeviceBridge)) {
    *ppvObject = ref(&bridge_);
    return S_OK;
  }
  return E_NOINTERFACE;
}

/* ---- device-level queries ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::TestCooperativeLevel() {
  return D3D_OK;
}

UINT STDMETHODCALLTYPE
MTLD3D9Device::GetAvailableTextureMem() {
  uint64_t size = mtlDevice().recommendedMaxWorkingSetSize();
  uint64_t limit = 0xFFE00000ull; // stay below 4 GiB, MB aligned
  return UINT(std::min(size, limit) & ~0xFFFFFull);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::EvictManagedResources() {
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDirect3D(IDirect3D9 **ppD3D9) {
  if (!ppD3D9)
    return D3DERR_INVALIDCALL;
  *ppD3D9 = ref(parent_.ptr());
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDeviceCaps(D3DCAPS9 *pCaps) {
  if (!pCaps)
    return D3DERR_INVALIDCALL;
  parent_->fillCaps(device_type_, pCaps);
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDisplayMode(UINT iSwapChain, D3DDISPLAYMODE *pMode) {
  if (iSwapChain != 0)
    return D3DERR_INVALIDCALL;
  return parent_->GetAdapterDisplayMode(0, pMode);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *pParameters) {
  if (!pParameters)
    return D3DERR_INVALIDCALL;
  pParameters->AdapterOrdinal = 0;
  pParameters->DeviceType = device_type_;
  pParameters->hFocusWindow = focus_window_;
  pParameters->BehaviorFlags = behavior_flags_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetCursorProperties(UINT XHotSpot, UINT YHotSpot, IDirect3DSurface9 *pCursorBitmap) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

void STDMETHODCALLTYPE
MTLD3D9Device::SetCursorPosition(int X, int Y, DWORD Flags) {
  D3D9_STUB_LOG();
}

BOOL STDMETHODCALLTYPE
MTLD3D9Device::ShowCursor(BOOL bShow) {
  D3D9_STUB_LOG();
  return FALSE;
}

/* ---- swap chain ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *pPresentationParameters, IDirect3DSwapChain9 **pSwapChain) {
  D3D9_STUB_LOG();
  if (pSwapChain)
    *pSwapChain = nullptr;
  return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetSwapChain(UINT iSwapChain, IDirect3DSwapChain9 **pSwapChain) {
  if (!pSwapChain)
    return D3DERR_INVALIDCALL;
  *pSwapChain = nullptr;
  if (iSwapChain != 0)
    return D3DERR_INVALIDCALL;
  *pSwapChain = ref(swapchain_.ptr());
  return D3D_OK;
}

UINT STDMETHODCALLTYPE
MTLD3D9Device::GetNumberOfSwapChains() {
  return 1;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::Reset(D3DPRESENT_PARAMETERS *pPresentationParameters) {
  if (!pPresentationParameters)
    return D3DERR_INVALIDCALL;
  waitIdle();
  render_target_ = nullptr;
  depth_stencil_ = nullptr;
  auto_depth_stencil_ = nullptr;
  state_ = {};
  recording_ = nullptr;
  swapchain_ = nullptr;
  HRESULT hr = initialize(*pPresentationParameters);
  if (FAILED(hr)) {
    ERR("d3d9: Reset failed: ", hr);
    return hr;
  }
  *pPresentationParameters = swapchain_->presentParameters();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ResetEx(D3DPRESENT_PARAMETERS *pPresentationParameters, D3DDISPLAYMODEEX *pFullscreenDisplayMode) {
  return Reset(pPresentationParameters);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::Present(const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion) {
  return swapchain_->Present(pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion, 0);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::PresentEx(
    const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion,
    DWORD dwFlags
) {
  return swapchain_->Present(pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion, dwFlags);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetBackBuffer(UINT iSwapChain, UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9 **ppBackBuffer) {
  if (iSwapChain != 0) {
    if (ppBackBuffer)
      *ppBackBuffer = nullptr;
    return D3DERR_INVALIDCALL;
  }
  return swapchain_->GetBackBuffer(iBackBuffer, Type, ppBackBuffer);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetRasterStatus(UINT iSwapChain, D3DRASTER_STATUS *pRasterStatus) {
  if (iSwapChain != 0)
    return D3DERR_INVALIDCALL;
  return swapchain_->GetRasterStatus(pRasterStatus);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetDialogBoxMode(BOOL bEnableDialogs) {
  return D3D_OK;
}

void STDMETHODCALLTYPE
MTLD3D9Device::SetGammaRamp(UINT iSwapChain, DWORD Flags, const D3DGAMMARAMP *pRamp) {
  D3D9_STUB_LOG();
}

void STDMETHODCALLTYPE
MTLD3D9Device::GetGammaRamp(UINT iSwapChain, D3DGAMMARAMP *pRamp) {
  if (!pRamp)
    return;
  for (unsigned i = 0; i < 256; i++) {
    WORD v = WORD(i * 257);
    pRamp->red[i] = pRamp->green[i] = pRamp->blue[i] = v;
  }
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateQuery(D3DQUERYTYPE Type, IDirect3DQuery9 **ppQuery) {
  D3D9_STUB_LOG();
  if (ppQuery)
    *ppQuery = nullptr;
  return D3DERR_NOTAVAILABLE;
}

/* ---- IDirect3DDevice9Ex ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetConvolutionMonoKernel(UINT width, UINT height, float *rows, float *columns) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ComposeRects(
    IDirect3DSurface9 *pSrc, IDirect3DSurface9 *pDst, IDirect3DVertexBuffer9 *pSrcRectDescs, UINT NumRects,
    IDirect3DVertexBuffer9 *pDstRectDescs, D3DCOMPOSERECTSOP Operation, int Xoffset, int Yoffset
) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetGPUThreadPriority(INT *pPriority) {
  if (!pPriority)
    return D3DERR_INVALIDCALL;
  *pPriority = 0;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetGPUThreadPriority(INT Priority) {
  return (Priority < -7 || Priority > 7) ? D3DERR_INVALIDCALL : D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::WaitForVBlank(UINT iSwapChain) {
  return iSwapChain == 0 ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CheckResourceResidency(IDirect3DResource9 **pResourceArray, UINT32 NumResources) {
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetMaximumFrameLatency(UINT MaxLatency) {
  if (MaxLatency > 20)
    return D3DERR_INVALIDCALL;
  queue().SetMaxLatency(MaxLatency ? MaxLatency : 3);
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetMaximumFrameLatency(UINT *pMaxLatency) {
  if (!pMaxLatency)
    return D3DERR_INVALIDCALL;
  *pMaxLatency = queue().GetMaxLatency();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CheckDeviceState(HWND hDestinationWindow) {
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDisplayModeEx(UINT iSwapChain, D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) {
  if (iSwapChain != 0)
    return D3DERR_INVALIDCALL;
  return parent_->GetAdapterDisplayModeEx(0, pMode, pRotation);
}

} // namespace dxmt

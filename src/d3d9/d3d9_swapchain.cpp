#include "d3d9_swapchain.hpp"
#include "d3d9_device.hpp"
#include "wsi_window.hpp"

namespace dxmt {

MTLD3D9SwapChain::MTLD3D9SwapChain(MTLD3D9Device *device, HWND hwnd, const D3DPRESENT_PARAMETERS &params) :
    MTLD3D9DeviceChild(device),
    hwnd_(hwnd),
    params_(params) {}

MTLD3D9SwapChain::~MTLD3D9SwapChain() {
  if (native_view_) {
    device_->waitIdle();
    WMT::ReleaseMetalView(native_view_);
    native_view_ = {};
  }
}

bool
MTLD3D9SwapChain::initialize() {
  if (!params_.BackBufferWidth || !params_.BackBufferHeight) {
    uint32_t width = 0, height = 0;
    wsi::getWindowSize(hwnd_, &width, &height);
    if (!params_.BackBufferWidth)
      params_.BackBufferWidth = width ? width : 1;
    if (!params_.BackBufferHeight)
      params_.BackBufferHeight = height ? height : 1;
  }
  if (params_.BackBufferFormat == D3DFMT_UNKNOWN)
    params_.BackBufferFormat = D3DFMT_X8R8G8B8;
  if (!params_.BackBufferCount)
    params_.BackBufferCount = 1;

  D3D9FormatInfo format_info;
  if (!D3D9LookupFormat(params_.BackBufferFormat, format_info)) {
    ERR("d3d9: unsupported back buffer format ", params_.BackBufferFormat);
    return false;
  }

  native_view_ = WMT::CreateMetalViewFromHWND((intptr_t)hwnd_, device_->mtlDevice(), layer_weak_);
  if (!native_view_) {
    ERR("d3d9: failed to create a Metal view for the window");
    return false;
  }

  presenter_ = Rc(new Presenter(device_->mtlDevice(), layer_weak_, device_->queue().cmd_library, 1.0f, 1));
  presenter_->changeLayerProperties(
      format_info.pixel_format, WMTColorSpaceSRGB, params_.BackBufferWidth, params_.BackBufferHeight, 1
  );

  MTLD3D9Surface *backbuffer = nullptr;
  if (FAILED(D3D9CreateGpuSurface(
          device_, params_.BackBufferWidth, params_.BackBufferHeight, params_.BackBufferFormat,
          D3DUSAGE_RENDERTARGET, this, &backbuffer
      )))
    return false;
  backbuffer_ = backbuffer;
  return true;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::QueryInterface(REFIID riid, void **ppvObject) {
  if (!ppvObject)
    return E_POINTER;
  *ppvObject = nullptr;
  if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DSwapChain9) || riid == __uuidof(IDirect3DSwapChain9Ex)) {
    *ppvObject = ref(this);
    return S_OK;
  }
  return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::Present(
    const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion, DWORD dwFlags
) {
  if (pSourceRect || pDestRect || hDestWindowOverride || pDirtyRegion)
    D3D9_STUB_LOG(); // presenting a sub-rectangle or to another window isn't handled yet

  auto &queue = device_->queue();
  auto chunk = queue.CurrentChunk();
  chunk->signal_frame_latency_fence_ = queue.CurrentFrameSeq();
  chunk->emitcc([presenter = presenter_, backbuffer = backbuffer_->texture(),
                 state = presenter_->synchronizeLayerProperties()](ArgumentEncodingContext &ctx) mutable {
    ctx.present(backbuffer, presenter, 0, state.metadata);
  });
  queue.CommitCurrentChunk();
  queue.PresentBoundary();
  present_count_++;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetFrontBufferData(IDirect3DSurface9 *pDestSurface) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetBackBuffer(UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9 **ppBackBuffer) {
  if (!ppBackBuffer)
    return D3DERR_INVALIDCALL;
  *ppBackBuffer = nullptr;
  if (iBackBuffer != 0)
    return D3DERR_INVALIDCALL;
  *ppBackBuffer = ref(backbuffer_.ptr());
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetRasterStatus(D3DRASTER_STATUS *pRasterStatus) {
  if (!pRasterStatus)
    return D3DERR_INVALIDCALL;
  pRasterStatus->InVBlank = TRUE;
  pRasterStatus->ScanLine = 0;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetDisplayMode(D3DDISPLAYMODE *pMode) {
  return device_->GetDisplayMode(0, pMode);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetPresentParameters(D3DPRESENT_PARAMETERS *pPresentationParameters) {
  if (!pPresentationParameters)
    return D3DERR_INVALIDCALL;
  *pPresentationParameters = params_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetLastPresentCount(UINT *pLastPresentCount) {
  if (!pLastPresentCount)
    return D3DERR_INVALIDCALL;
  *pLastPresentCount = present_count_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetPresentStats(D3DPRESENTSTATS *pPresentationStatistics) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetDisplayModeEx(D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) {
  return device_->GetDisplayModeEx(0, pMode, pRotation);
}

} // namespace dxmt

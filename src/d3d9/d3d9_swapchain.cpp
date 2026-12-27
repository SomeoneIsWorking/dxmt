#include "d3d9_swapchain.hpp"
#include "d3d9_device.hpp"
#include "wsi_window.hpp"
#include <cstring>

namespace dxmt {

MTLD3D9SwapChain::MTLD3D9SwapChain(
    MTLD3D9Device *device, HWND hwnd, const D3DPRESENT_PARAMETERS &params, D3D9Pacing pacing
) :
    MTLD3D9DeviceChild(device),
    hwnd_(hwnd),
    params_(params),
    pacing_(pacing) {}

MTLD3D9SwapChain::~MTLD3D9SwapChain() {
  if (native_view_) {
    device_->waitIdle("swap chain release");
    if (presenter_)
      presenter_->finishFrameDump();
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

  D3D9Format format_info;
  if (!D3D9QueryFormat(device_->mtlDevice(), params_.BackBufferFormat, format_info)) {
    ERR("d3d9: unsupported back buffer format ", params_.BackBufferFormat);
    return false;
  }

  native_view_ = WMT::CreateMetalViewFromHWND((intptr_t)hwnd_, device_->mtlDevice(), layer_weak_);
  if (!native_view_) {
    ERR("d3d9: failed to create a Metal view for the window");
    return false;
  }

  D3DDISPLAYMODEEX mode = {};
  D3D9CurrentDisplayMode(mode);
  if (pacing_ == D3D9Pacing::Display)
    pacer_.configure(params_.PresentationInterval, mode.RefreshRate);
  device_->callLog().swapChain(params_, mode.RefreshRate);

  presenter_ = Rc(new Presenter(device_->mtlDevice(), layer_weak_, device_->queue().cmd_library, 1.0f, 1));
  presenter_->changeDisplaySync(pacer_.active());
  // a Metal layer holds only 8-bit-per-channel and wider formats; the presenter's shader draws a 16-bit
  // back buffer into it
  presenter_->changeLayerProperties(
      WMTPixelFormatBGRA8Unorm, WMTColorSpaceSRGB, params_.BackBufferWidth, params_.BackBufferHeight, 1
  );

  D3D9Image::Desc desc = {params_.BackBufferFormat, D3DPOOL_DEFAULT, D3DUSAGE_RENDERTARGET,
                          params_.BackBufferWidth, params_.BackBufferHeight, 1, 1};
  Rc<D3D9Image> backbuffer;
  if (FAILED(D3D9Image::create(device_, desc, backbuffer)) || FAILED(D3D9Image::create(device_, desc, front_)))
    return false;
  backbuffer_ = std::make_unique<MTLD3D9Surface>(device_, std::move(backbuffer), 0, this);
  return true;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::QueryInterface(REFIID riid, void **ppvObject) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DSwapChain9) || riid == __uuidof(IDirect3DSwapChain9Ex)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::Present(
    const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion, DWORD dwFlags
) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "Present", 0, this, [&]() -> HRESULT {
    if (pSourceRect || pDestRect || hDestWindowOverride || pDirtyRegion)
      D3D9_STUB_LOG("IDirect3DSwapChain9::Present"); // presenting a sub-rectangle or to another window isn't handled yet

    auto &queue = device_->queue();
    auto &stream = device_->stream();
    stream.endPass();
    auto chunk = queue.CurrentChunk();
    chunk->signal_frame_latency_fence_ = queue.CurrentFrameSeq();
    // Keep what is presented, for GetFrontBufferData: the app may draw into the back buffer
    // straight after Present (DISCARD allows it), so it can't be read from there later.
    chunk->emitcc([backbuffer = backbuffer_->texture(), front = front_->texture(), width = params_.BackBufferWidth,
                   height = params_.BackBufferHeight](ArgumentEncodingContext &ctx) {
      ctx.startBlitPass();
      auto src = ctx.access(backbuffer, 0u, 0u, ResourceAccess::Read);
      auto dst = ctx.access(front, 0u, 0u, ResourceAccess::Write);
      auto &cmd = ctx.encodeBlitCommand<wmtcmd_blit_copy_from_texture_to_texture>();
      cmd.type = WMTBlitCommandCopyFromTextureToTexture;
      cmd.src = src;
      cmd.src_slice = 0;
      cmd.src_level = 0;
      cmd.src_origin = {0, 0, 0};
      cmd.src_size = {width, height, 1};
      cmd.dst = dst;
      cmd.dst_slice = 0;
      cmd.dst_level = 0;
      cmd.dst_origin = {0, 0, 0};
      ctx.endPass();
    });
    chunk->emitcc([presenter = presenter_, backbuffer = backbuffer_->texture(),
                   state = presenter_->synchronizeLayerProperties()](ArgumentEncodingContext &ctx) mutable {
      ctx.present(backbuffer, presenter, 0, state.metadata);
    });
    stream.commit();
    device_->trace().present();
    device_->callLog().present();
    {
      D3D9Trace::Step step(device_->trace(), "present", "frame latency wait");
      queue.PresentBoundary();
    }
    {
      D3D9Trace::Step step(device_->trace(), "present", "frame pacing wait");
      pacer_.wait();
    }
    present_count_++;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetFrontBufferData(IDirect3DSurface9 *pDestSurface) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "GetFrontBufferData", 0, this, [&]() -> HRESULT {
    // The destination is an A8R8G8B8 system-memory surface the size of the display; a windowed
    // swap chain's image lands at its client area's position on screen, clipped to the surface.
    if (!pDestSurface)
      return D3DERR_INVALIDCALL;
    auto dst = static_cast<MTLD3D9Surface *>(pDestSurface);
    auto dst_desc = dst->desc();
    if (dst->texture() || dst_desc.Pool != D3DPOOL_SYSTEMMEM || dst_desc.Format != D3DFMT_A8R8G8B8)
      return D3DERR_INVALIDCALL;
    uint8_t *dst_data;
    uint32_t dst_pitch;
    HRESULT hr = dst->image()->cpuData(dst->subresource(), dst_data, dst_pitch);
    if (FAILED(hr))
      return hr;
    bool opaque = params_.BackBufferFormat == D3DFMT_X8R8G8B8;
    if (!opaque && params_.BackBufferFormat != D3DFMT_A8R8G8B8) {
      ERR("d3d9: GetFrontBufferData from a ", params_.BackBufferFormat, " back buffer isn't handled yet");
      return D3DERR_INVALIDCALL;
    }

    POINT origin = {0, 0};
    if (params_.Windowed)
      ClientToScreen(hwnd_, &origin);
    return device_->stream().readTexture(
        front_->texture(), 0, 0, 0, 0, 0, params_.BackBufferWidth, params_.BackBufferHeight, params_.BackBufferWidth * 4,
        params_.BackBufferHeight,
        [&](const uint8_t *rows, uint32_t bytes_per_row) {
          for (uint32_t y = 0; y < params_.BackBufferHeight; y++) {
            int64_t dst_y = int64_t(origin.y) + y;
            if (dst_y < 0 || dst_y >= int64_t(dst_desc.Height))
              continue;
            for (uint32_t x = 0; x < params_.BackBufferWidth; x++) {
              int64_t dst_x = int64_t(origin.x) + x;
              if (dst_x < 0 || dst_x >= int64_t(dst_desc.Width))
                continue;
              uint8_t *out = dst_data + size_t(dst_y) * dst_pitch + size_t(dst_x) * 4;
              std::memcpy(out, rows + size_t(y) * bytes_per_row + size_t(x) * 4, 4);
              if (opaque)
                out[3] = 0xff;
            }
          }
        }
    );
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetBackBuffer(UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9 **ppBackBuffer) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "GetBackBuffer", 0, this, [&]() -> HRESULT {
    if (!ppBackBuffer)
      return D3DERR_INVALIDCALL;
    *ppBackBuffer = nullptr;
    if (iBackBuffer != 0)
      return D3DERR_INVALIDCALL;
    *ppBackBuffer = ref(backbuffer_.get());
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetRasterStatus(D3DRASTER_STATUS *pRasterStatus) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "GetRasterStatus", 0, this, [&]() -> HRESULT {
    if (!pRasterStatus)
      return D3DERR_INVALIDCALL;
    pRasterStatus->InVBlank = TRUE;
    pRasterStatus->ScanLine = 0;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetDisplayMode(D3DDISPLAYMODE *pMode) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "GetDisplayMode", 0, this, [&]() -> HRESULT {
    return device_->GetDisplayMode(0, pMode);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetPresentParameters(D3DPRESENT_PARAMETERS *pPresentationParameters) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "GetPresentParameters", 0, this, [&]() -> HRESULT {
    if (!pPresentationParameters)
      return D3DERR_INVALIDCALL;
    *pPresentationParameters = params_;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetLastPresentCount(UINT *pLastPresentCount) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "GetLastPresentCount", 0, this, [&]() -> HRESULT {
    if (!pLastPresentCount)
      return D3DERR_INVALIDCALL;
    *pLastPresentCount = present_count_;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetPresentStats(D3DPRESENTSTATS *pPresentationStatistics) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "GetPresentStats", 0, this, [&]() -> HRESULT {
    D3D9_STUB_LOG("IDirect3DSwapChain9::GetPresentStats");
    return D3DERR_INVALIDCALL;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9SwapChain::GetDisplayModeEx(D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) {
  return D3D9Method(&this->device_->calls(), "IDirect3DSwapChain9", "GetDisplayModeEx", 0, this, [&]() -> HRESULT {
    return device_->GetDisplayModeEx(0, pMode, pRotation);
  });
}

} // namespace dxmt

#pragma once

#include "com/com_pointer.hpp"
#include "d3d9_device_child.hpp"
#include "d3d9_frame_pacer.hpp"
#include "d3d9_surface.hpp"
#include "dxmt_presenter.hpp"
#include <memory>

namespace dxmt {

enum class D3D9Pacing {
  Display, // Present waits for the display's refresh
  None,    // Present returns at once: DirectDraw shows the primary after every change to it
};

/*
 * The implicit swap chain: one back buffer, windowed, presented through
 * DXMT's Presenter onto a CAMetalLayer attached to the window. Present also
 * copies the back buffer into front_, which GetFrontBufferData reads. The back
 * buffer counts its references on the swap chain.
 */
class MTLD3D9SwapChain final : public MTLD3D9DeviceChild<IDirect3DSwapChain9Ex>, public D3D9SurfaceContainer {
public:
  MTLD3D9SwapChain(
      MTLD3D9Device *device, HWND hwnd, const D3DPRESENT_PARAMETERS &params, D3D9Pacing pacing = D3D9Pacing::Display
  );
  ~MTLD3D9SwapChain();

  /* creates the Metal view and the back buffer; false on failure */
  bool initialize();

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  HRESULT STDMETHODCALLTYPE
  Present(const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion,
          DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE GetFrontBufferData(IDirect3DSurface9 *pDestSurface) override;
  HRESULT STDMETHODCALLTYPE
  GetBackBuffer(UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9 **ppBackBuffer) override;
  HRESULT STDMETHODCALLTYPE GetRasterStatus(D3DRASTER_STATUS *pRasterStatus) override;
  HRESULT STDMETHODCALLTYPE GetDisplayMode(D3DDISPLAYMODE *pMode) override;
  HRESULT STDMETHODCALLTYPE
  GetDevice(IDirect3DDevice9 **ppDevice) override {
    return MTLD3D9DeviceChild::GetDevice(ppDevice);
  }
  HRESULT STDMETHODCALLTYPE GetPresentParameters(D3DPRESENT_PARAMETERS *pPresentationParameters) override;
  HRESULT STDMETHODCALLTYPE GetLastPresentCount(UINT *pLastPresentCount) override;
  HRESULT STDMETHODCALLTYPE GetPresentStats(D3DPRESENTSTATS *pPresentationStatistics) override;
  HRESULT STDMETHODCALLTYPE GetDisplayModeEx(D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) override;

  IUnknown *
  containerInterface() override {
    return static_cast<IDirect3DSwapChain9Ex *>(this);
  }

  void
  containerAddRefPrivate() override {
    AddRefPrivate();
  }

  void
  containerReleasePrivate() override {
    ReleasePrivate();
  }

  MTLD3D9Surface *
  backBuffer() const {
    return backbuffer_.get();
  }

  const D3DPRESENT_PARAMETERS &
  presentParameters() const {
    return params_;
  }

private:
  HWND hwnd_;
  D3DPRESENT_PARAMETERS params_;
  WMT::Object native_view_;
  WMT::MetalLayer layer_weak_;
  Rc<Presenter> presenter_;
  std::unique_ptr<MTLD3D9Surface> backbuffer_;
  Rc<D3D9Image> front_; // what was presented last, copied from the back buffer
  D3D9Pacing pacing_;
  D3D9FramePacer pacer_;
  UINT present_count_ = 0;
};

} // namespace dxmt

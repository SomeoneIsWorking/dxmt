#pragma once

#include "com/com_object.hpp"
#include "com/com_pointer.hpp"
#include "d3d9_device.hpp"
#include "d3d9_display.hpp"
#include "d3d9_interface.hpp"
#include "d3d9_swapchain.hpp"
#include "ddraw_include.hpp"
#include <vector>

namespace dxmt {

class MTLDDrawSurface;

struct DDrawMode {
  DWORD width;
  DWORD height;
  DWORD bpp;
  DWORD refresh;
};

/*
 * The DirectDraw object, one implementation behind IDirectDraw, 2, 4 and 7 and IDirect3D7. Methods
 * whose signature differs between versions are overloads; the rest serve every version. Display
 * modes of any bit depth are emulated on the display's 32-bit mode: the display changes size only.
 */
class MTLDDraw final
    : public ComObjectWithInitialRef<IDirectDraw7, IDirectDraw4, IDirectDraw2, IDirectDraw, d3d7::IDirect3D7> {
public:
  // `initialized` is false for an object made through the class factory, which waits for Initialize.
  MTLDDraw(Com<MTLD3D9Interface> d3d9, bool initialized);
  ~MTLDDraw();

  MTLD3D9Interface *
  d3d9() const {
    return d3d9_.ptr();
  }

  const DDrawMode &
  mode() const {
    return mode_;
  }

  HWND
  cooperativeWindow() const {
    return window_;
  }

  DWORD
  cooperativeLevel() const {
    return level_;
  }

  // The d3d9 core device every surface lives on, made on first use; null if it can't be.
  MTLD3D9Device *device();

  MTLDDrawSurface *
  primary() const {
    return primary_;
  }
  // A CreateSurface call made `surface` (the first of its chain), or it's gone.
  void surfaceCreated(MTLDDrawSurface *surface);
  void surfaceDestroyed(MTLDDrawSurface *surface);
  // Shows the primary surface: the whole of it in full screen, else what lies under the window.
  void presentPrimary();
  void
  primaryPaletteChanged() {
    presentPrimary();
  }

  /* IUnknown */
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  /* every version */
  HRESULT STDMETHODCALLTYPE Compact() override;
  HRESULT STDMETHODCALLTYPE
  CreateClipper(DWORD dwFlags, LPDIRECTDRAWCLIPPER *lplpDDClipper, IUnknown *pUnkOuter) override;
  HRESULT STDMETHODCALLTYPE CreatePalette(
      DWORD dwFlags, LPPALETTEENTRY lpColorTable, LPDIRECTDRAWPALETTE *lplpDDPalette, IUnknown *pUnkOuter
  ) override;
  HRESULT STDMETHODCALLTYPE FlipToGDISurface() override;
  HRESULT STDMETHODCALLTYPE GetCaps(LPDDCAPS lpDDDriverCaps, LPDDCAPS lpDDHELCaps) override;
  HRESULT STDMETHODCALLTYPE GetFourCCCodes(LPDWORD lpNumCodes, LPDWORD lpCodes) override;
  HRESULT STDMETHODCALLTYPE GetMonitorFrequency(LPDWORD lpdwFrequency) override;
  HRESULT STDMETHODCALLTYPE GetScanLine(LPDWORD lpdwScanLine) override;
  HRESULT STDMETHODCALLTYPE GetVerticalBlankStatus(WINBOOL *lpbIsInVB) override;
  HRESULT STDMETHODCALLTYPE Initialize(GUID *lpGUID) override;
  HRESULT STDMETHODCALLTYPE RestoreDisplayMode() override;
  HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND hWnd, DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE WaitForVerticalBlank(DWORD dwFlags, HANDLE hEvent) override;

  /* IDirectDraw, IDirectDraw2: DDSURFACEDESC */
  HRESULT STDMETHODCALLTYPE
  CreateSurface(LPDDSURFACEDESC lpDDSurfaceDesc, LPDIRECTDRAWSURFACE *lplpDDSurface, IUnknown *pUnkOuter) override;
  HRESULT STDMETHODCALLTYPE
  DuplicateSurface(LPDIRECTDRAWSURFACE lpDDSurface, LPDIRECTDRAWSURFACE *lplpDupDDSurface) override;
  HRESULT STDMETHODCALLTYPE EnumDisplayModes(
      DWORD dwFlags, LPDDSURFACEDESC lpDDSurfaceDesc, LPVOID lpContext, LPDDENUMMODESCALLBACK lpEnumModesCallback
  ) override;
  HRESULT STDMETHODCALLTYPE EnumSurfaces(
      DWORD dwFlags, LPDDSURFACEDESC lpDDSD, LPVOID lpContext, LPDDENUMSURFACESCALLBACK lpEnumSurfacesCallback
  ) override;
  HRESULT STDMETHODCALLTYPE GetDisplayMode(LPDDSURFACEDESC lpDDSurfaceDesc) override;
  HRESULT STDMETHODCALLTYPE GetGDISurface(LPDIRECTDRAWSURFACE *lplpGDIDDSurface) override;
  HRESULT STDMETHODCALLTYPE SetDisplayMode(DWORD dwWidth, DWORD dwHeight, DWORD dwBPP) override;
  HRESULT STDMETHODCALLTYPE
  SetDisplayMode(DWORD dwWidth, DWORD dwHeight, DWORD dwBPP, DWORD dwRefreshRate, DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE GetAvailableVidMem(LPDDSCAPS lpDDCaps, LPDWORD lpdwTotal, LPDWORD lpdwFree) override;

  /* IDirectDraw4, IDirectDraw7: DDSURFACEDESC2 */
  HRESULT STDMETHODCALLTYPE
  CreateSurface(LPDDSURFACEDESC2 lpDDSurfaceDesc, LPDIRECTDRAWSURFACE4 *lplpDDSurface, IUnknown *pUnkOuter) override;
  HRESULT STDMETHODCALLTYPE
  CreateSurface(LPDDSURFACEDESC2 lpDDSurfaceDesc, LPDIRECTDRAWSURFACE7 *lplpDDSurface, IUnknown *pUnkOuter) override;
  HRESULT STDMETHODCALLTYPE
  DuplicateSurface(LPDIRECTDRAWSURFACE4 lpDDSurface, LPDIRECTDRAWSURFACE4 *lplpDupDDSurface) override;
  HRESULT STDMETHODCALLTYPE
  DuplicateSurface(LPDIRECTDRAWSURFACE7 lpDDSurface, LPDIRECTDRAWSURFACE7 *lplpDupDDSurface) override;
  HRESULT STDMETHODCALLTYPE EnumDisplayModes(
      DWORD dwFlags, LPDDSURFACEDESC2 lpDDSurfaceDesc, LPVOID lpContext, LPDDENUMMODESCALLBACK2 lpEnumModesCallback
  ) override;
  HRESULT STDMETHODCALLTYPE EnumSurfaces(
      DWORD dwFlags, LPDDSURFACEDESC2 lpDDSD, LPVOID lpContext, LPDDENUMSURFACESCALLBACK2 lpEnumSurfacesCallback
  ) override;
  HRESULT STDMETHODCALLTYPE EnumSurfaces(
      DWORD dwFlags, LPDDSURFACEDESC2 lpDDSD, LPVOID lpContext, LPDDENUMSURFACESCALLBACK7 lpEnumSurfacesCallback
  ) override;
  HRESULT STDMETHODCALLTYPE GetDisplayMode(LPDDSURFACEDESC2 lpDDSurfaceDesc) override;
  HRESULT STDMETHODCALLTYPE GetGDISurface(LPDIRECTDRAWSURFACE4 *lplpGDIDDSurface) override;
  HRESULT STDMETHODCALLTYPE GetGDISurface(LPDIRECTDRAWSURFACE7 *lplpGDIDDSurface) override;
  HRESULT STDMETHODCALLTYPE GetAvailableVidMem(LPDDSCAPS2 lpDDCaps, LPDWORD lpdwTotal, LPDWORD lpdwFree) override;
  HRESULT STDMETHODCALLTYPE GetSurfaceFromDC(HDC hdc, LPDIRECTDRAWSURFACE4 *pSurf) override;
  HRESULT STDMETHODCALLTYPE GetSurfaceFromDC(HDC hdc, LPDIRECTDRAWSURFACE7 *pSurf) override;
  HRESULT STDMETHODCALLTYPE RestoreAllSurfaces() override;
  HRESULT STDMETHODCALLTYPE TestCooperativeLevel() override;
  HRESULT STDMETHODCALLTYPE GetDeviceIdentifier(LPDDDEVICEIDENTIFIER pDDDI, DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE GetDeviceIdentifier(LPDDDEVICEIDENTIFIER2 pDDDI, DWORD dwFlags) override;

  /* IDirectDraw7 */
  HRESULT STDMETHODCALLTYPE StartModeTest(LPSIZE pModes, DWORD dwNumModes, DWORD dwFlags) override;
  HRESULT STDMETHODCALLTYPE EvaluateMode(DWORD dwFlags, DWORD *pTimeout) override;

  /* IDirect3D7 */
  HRESULT STDMETHODCALLTYPE EnumDevices(d3d7::LPD3DENUMDEVICESCALLBACK7 cb, void *ctx) override;
  HRESULT STDMETHODCALLTYPE
  CreateDevice(REFCLSID rclsid, IDirectDrawSurface7 *surface, d3d7::IDirect3DDevice7 **device) override;
  HRESULT STDMETHODCALLTYPE
  CreateVertexBuffer(d3d7::D3DVERTEXBUFFERDESC *desc, d3d7::IDirect3DVertexBuffer7 **buffer, DWORD flags) override;
  HRESULT STDMETHODCALLTYPE
  EnumZBufferFormats(REFCLSID device_iid, d3d7::LPD3DENUMPIXELFORMATSCALLBACK cb, void *ctx) override;
  HRESULT STDMETHODCALLTYPE EvictManagedTextures() override;

private:
  // The display's modes at each emulated bit depth, smallest first.
  std::vector<DDrawMode> modes() const;
  HRESULT setMode(const DDrawMode &mode);
  template <typename Desc, typename Callback>
  HRESULT enumModes(DWORD flags, const Desc *filter, void *context, Callback callback);
  template <typename Desc> HRESULT describeMode(Desc *desc);
  bool
  fullscreen() const {
    return (level_ & (DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN)) == (DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
  }
  // The window the primary is shown in.
  HWND presentWindow() const;
  template <typename Desc, typename Callback>
  HRESULT enumSurfaces(DWORD flags, Desc *filter, void *context, Callback callback, int version);
  HRESULT gdiSurface(int version, void **out);

  Com<MTLD3D9Interface> d3d9_;
  D3D9Display display_;
  DDrawMode desktop_ = {};
  DDrawMode mode_ = {};
  bool mode_set_ = false;
  HWND window_ = nullptr;
  DWORD level_ = 0;
  DWORD vblank_toggle_ = 0;
  bool initialized_;

  // a hidden window the core device is made on; the primary presents through present_chain_
  HWND device_window_ = nullptr;
  Com<MTLD3D9Device> device_;
  MTLDDrawSurface *primary_ = nullptr;
  std::vector<MTLDDrawSurface *> surfaces_; // the first surface of each CreateSurface call
  Com<MTLD3D9SwapChain, false> present_chain_;
  HWND present_window_ = nullptr;
  Com<MTLD3D9Surface> p8_staging_; // a P8 primary converted through its palette
};

// The DDCAPS this implementation reports, `dwSize` as the caller set it.
void DDrawFillCaps(DDCAPS *caps, DWORD vidmem_total, DWORD vidmem_free);

// Makes a DirectDraw object and returns its `riid` interface; `initialized` as for MTLDDraw.
HRESULT DDrawCreate(REFIID riid, void **ppDD, bool initialized = true);

} // namespace dxmt

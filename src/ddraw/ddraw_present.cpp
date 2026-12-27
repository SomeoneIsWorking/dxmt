/*
 * The DirectDraw object's core device and the primary surface on screen.
 */

#include "ddraw_clipper.hpp"
#include "ddraw_log.hpp"
#include "ddraw_interface.hpp"
#include "ddraw_palette.hpp"
#include "ddraw_surface.hpp"
#include "log/log.hpp"
#include <algorithm>

namespace dxmt {

namespace {

constexpr wchar_t kDeviceWindowClass[] = L"dxmt_ddraw_device";

HWND
CreateDeviceWindow() {
  WNDCLASSW wc = {};
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = kDeviceWindowClass;
  // a second registration fails harmlessly: the class is already there
  RegisterClassW(&wc);
  return CreateWindowExW(
      WS_EX_TOOLWINDOW, kDeviceWindowClass, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr
  );
}

} // namespace

MTLD3D9Device *
MTLDDraw::device() {
  if (device_)
    return device_.ptr();
  if (!device_window_)
    device_window_ = CreateDeviceWindow();
  if (!device_window_) {
    ERR("ddraw: can't create the device window");
    return nullptr;
  }
  D3DPRESENT_PARAMETERS pp = {};
  pp.Windowed = TRUE;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.BackBufferWidth = 1;
  pp.BackBufferHeight = 1;
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.hDeviceWindow = device_window_;
  IDirect3DDevice9 *device = nullptr;
  HRESULT hr = d3d9_->CreateDevice(
      0, D3DDEVTYPE_HAL, device_window_, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &pp, &device
  );
  if (FAILED(hr)) {
    ERR("ddraw: can't create the d3d9 core device: ", hr);
    return nullptr;
  }
  device_ = static_cast<MTLD3D9Device *>(device);
  device->Release();
  return device_.ptr();
}

void
MTLDDraw::surfaceCreated(MTLDDrawSurface *surface) {
  surfaces_.push_back(surface);
  if (surface->isPrimary())
    primary_ = surface;
}

void
MTLDDraw::surfaceDestroyed(MTLDDrawSurface *surface) {
  surfaces_.erase(std::remove(surfaces_.begin(), surfaces_.end(), surface), surfaces_.end());
  if (primary_ == surface) {
    primary_ = nullptr;
    present_chain_ = nullptr;
    present_window_ = nullptr;
    p8_staging_ = nullptr;
  }
}

HWND
MTLDDraw::presentWindow() const {
  if (!fullscreen() && primary_ && primary_->clipper() && primary_->clipper()->window())
    return primary_->clipper()->window();
  return window_;
}

void
MTLDDraw::presentPrimary() {
  auto skipped = [](const char *why) {
    if (DDrawTracing())
      TRACE("ddraw: present skipped: ", why);
  };
  if (!primary_ || !device_)
    return skipped("no primary surface or device");
  HWND window = presentWindow();
  if (!window || !IsWindow(window))
    return skipped("no window");

  RECT source;
  UINT width, height;
  if (fullscreen()) {
    width = mode_.width;
    height = mode_.height;
    source = {0, 0, LONG(width), LONG(height)};
  } else {
    // windowed, the primary is the screen: show the part of it under the window's client area
    RECT client;
    GetClientRect(window, &client);
    POINT origin = {0, 0};
    ClientToScreen(window, &origin);
    width = UINT(client.right);
    height = UINT(client.bottom);
    RECT on_screen = {origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
    RECT bounds = {0, 0, LONG(primary_->desc().dwWidth), LONG(primary_->desc().dwHeight)};
    if (!IntersectRect(&source, &on_screen, &bounds))
      return skipped("the window is off the primary");
  }
  if (!width || !height)
    return skipped("the window has no client area");

  auto *chain = present_chain_.ptr();
  if (!chain || present_window_ != window || chain->presentParameters().BackBufferWidth != width ||
      chain->presentParameters().BackBufferHeight != height) {
    present_chain_ = nullptr;
    D3DPRESENT_PARAMETERS pp = {};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferWidth = width;
    pp.BackBufferHeight = height;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferCount = 1;
    pp.hDeviceWindow = window;
    chain = new MTLD3D9SwapChain(device_.ptr(), window, pp, D3D9Pacing::None);
    present_chain_ = chain;
    if (!chain->initialize()) {
      ERR("ddraw: can't present into window ", window);
      present_chain_ = nullptr;
      return;
    }
    present_window_ = window;
  }

  MTLD3D9Surface *shown = primary_->core();
  if (primary_->format() == D3DFMT_P8) {
    // the indices turn into colours through the primary's palette
    if (!p8_staging_) {
      MTLD3D9Surface *staging = nullptr;
      if (FAILED(D3D9CreateSurface(
              device_.ptr(), primary_->desc().dwWidth, primary_->desc().dwHeight, D3DFMT_X8R8G8B8,
              D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, &staging
          )))
        return;
      p8_staging_ = staging;
      staging->Release();
    }
    uint8_t *indices;
    uint32_t pitch;
    if (FAILED(shown->image()->cpuData(shown->subresource(), indices, pitch)))
      return;
    PALETTEENTRY gray[256];
    for (int i = 0; i < 256; i++)
      gray[i] = {BYTE(i), BYTE(i), BYTE(i), 0};
    const PALETTEENTRY *colors = primary_->palette() ? primary_->palette()->colors() : gray;
    auto &image = *p8_staging_->image();
    uint32_t w = primary_->desc().dwWidth, h = primary_->desc().dwHeight;
    std::vector<uint8_t> rows(size_t(w) * 4 * h);
    D3D9ConvertRows(shown->image()->format(), indices, pitch, rows.data(), w * 4, w, h, colors);
    image.uploadRows(0, {0, 0, LONG(w), LONG(h)}, rows.data(), w * 4);
    shown = p8_staging_.ptr();
  }
  device_->StretchRect(shown, &source, chain->backBuffer(), nullptr, D3DTEXF_POINT);
  chain->Present(nullptr, nullptr, nullptr, nullptr, 0);
  if (DDrawTracing())
    TRACE("ddraw: presented ", source.left, ",", source.top, "-", source.right, ",", source.bottom, " to ", window);
}

} // namespace dxmt

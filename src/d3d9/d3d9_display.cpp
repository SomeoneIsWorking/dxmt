#include "d3d9_display.hpp"
#include "log/log.hpp"
#include <algorithm>
#include <tuple>

namespace dxmt {

namespace {

D3DDISPLAYMODEEX
ModeFromDevmode(const DEVMODEW &devmode) {
  D3DDISPLAYMODEEX mode = {};
  mode.Size = sizeof(D3DDISPLAYMODEEX);
  mode.Width = devmode.dmPelsWidth;
  mode.Height = devmode.dmPelsHeight;
  mode.RefreshRate = devmode.dmDisplayFrequency;
  mode.Format = D3DFMT_X8R8G8B8;
  mode.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE;
  return mode;
}

} // namespace

std::vector<D3DDISPLAYMODEEX>
D3D9DisplayModes(D3DFORMAT format) {
  std::vector<D3DDISPLAYMODEEX> modes;
  // the 16-bit modes are the 32-bit ones, emulated
  if (format != D3DFMT_X8R8G8B8 && format != D3DFMT_R5G6B5 && format != D3DFMT_X1R5G5B5)
    return modes;
  DEVMODEW devmode = {};
  devmode.dmSize = sizeof(devmode);
  for (DWORD i = 0; EnumDisplaySettingsExW(nullptr, i, &devmode, 0); i++) {
    if (devmode.dmBitsPerPel != 32)
      continue;
    auto mode = ModeFromDevmode(devmode);
    mode.Format = format;
    auto same = [&](const D3DDISPLAYMODEEX &m) {
      return m.Width == mode.Width && m.Height == mode.Height && m.RefreshRate == mode.RefreshRate;
    };
    if (std::find_if(modes.begin(), modes.end(), same) == modes.end())
      modes.push_back(mode);
  }
  std::sort(modes.begin(), modes.end(), [](const D3DDISPLAYMODEEX &a, const D3DDISPLAYMODEEX &b) {
    return std::tie(a.Width, a.Height, a.RefreshRate) < std::tie(b.Width, b.Height, b.RefreshRate);
  });
  return modes;
}

bool
D3D9CurrentDisplayMode(D3DDISPLAYMODEEX &mode) {
  DEVMODEW devmode = {};
  devmode.dmSize = sizeof(devmode);
  if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &devmode))
    return false;
  mode = ModeFromDevmode(devmode);
  return true;
}

D3D9Display::~D3D9Display() {
  restore();
}

HRESULT
D3D9Display::apply(HWND window, const D3DPRESENT_PARAMETERS &params) {
  if (params.Windowed) {
    restore();
    return D3D_OK;
  }
  if (!params.BackBufferWidth || !params.BackBufferHeight)
    return D3DERR_INVALIDCALL;
  HRESULT hr = setMode(params.BackBufferWidth, params.BackBufferHeight, params.FullScreen_RefreshRateInHz);
  if (FAILED(hr))
    return hr;
  cover(window);
  return D3D_OK;
}

HRESULT
D3D9Display::setMode(UINT width, UINT height, UINT refresh) {
  DEVMODEW devmode = {};
  devmode.dmSize = sizeof(devmode);
  devmode.dmPelsWidth = width;
  devmode.dmPelsHeight = height;
  devmode.dmBitsPerPel = 32;
  devmode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
  if (refresh) {
    devmode.dmDisplayFrequency = refresh;
    devmode.dmFields |= DM_DISPLAYFREQUENCY;
  }
  LONG result = ChangeDisplaySettingsExW(nullptr, &devmode, nullptr, CDS_FULLSCREEN, nullptr);
  if (result != DISP_CHANGE_SUCCESSFUL) {
    ERR("d3d9: can't set the display to ", width, "x", height, ": ", result);
    return D3DERR_NOTAVAILABLE;
  }
  mode_set_ = true;
  return D3D_OK;
}

void
D3D9Display::cover(HWND window) {
  if (window_ != window) {
    restoreWindow();
    window_ = window;
    style_ = GetWindowLongW(window, GWL_STYLE);
    exstyle_ = GetWindowLongW(window, GWL_EXSTYLE);
    GetWindowRect(window, &rect_);
  }
  MONITORINFO monitor = {};
  monitor.cbSize = sizeof(monitor);
  GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor);
  const RECT &r = monitor.rcMonitor;
  SetWindowLongW(window, GWL_STYLE, (style_ & ~(WS_CAPTION | WS_THICKFRAME)) | WS_POPUP | WS_SYSMENU);
  SetWindowLongW(window, GWL_EXSTYLE, exstyle_ & ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE));
  SetWindowPos(
      window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
      SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOACTIVATE
  );
}

void
D3D9Display::restore() {
  if (mode_set_) {
    mode_set_ = false;
    ChangeDisplaySettingsExW(nullptr, nullptr, nullptr, 0, nullptr);
  }
  restoreWindow();
}

void
D3D9Display::restoreWindow() {
  if (window_ && IsWindow(window_)) {
    SetWindowLongW(window_, GWL_STYLE, style_);
    SetWindowLongW(window_, GWL_EXSTYLE, exstyle_);
    SetWindowPos(
        window_, nullptr, rect_.left, rect_.top, rect_.right - rect_.left, rect_.bottom - rect_.top,
        SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE
    );
  }
  window_ = nullptr;
}

} // namespace dxmt

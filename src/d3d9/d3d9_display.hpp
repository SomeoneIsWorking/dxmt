#pragma once

#include "d3d9.h"
#include <vector>

namespace dxmt {

// A device's display: a full-screen device sets the mode it asks for and covers the monitor with
// its window; going windowed or ending the device puts both back.
class D3D9Display {
public:
  D3D9Display() = default;
  D3D9Display(const D3D9Display &) = delete;
  D3D9Display &operator=(const D3D9Display &) = delete;
  ~D3D9Display();

  HRESULT apply(HWND window, const D3DPRESENT_PARAMETERS &params);

  // Sets the display's mode at 32 bits per pixel; a refresh rate of 0 keeps the default.
  HRESULT setMode(UINT width, UINT height, UINT refresh);
  // Makes the window a borderless one over its whole monitor, remembering its style and place.
  void cover(HWND window);
  // Puts the covering window's style and place back as they were.
  void restoreWindow();
  // Puts the display's mode and the covering window back.
  void restore();

private:
  bool mode_set_ = false;
  HWND window_ = nullptr;
  LONG style_ = 0;
  LONG exstyle_ = 0;
  RECT rect_ = {};
};

// The display's modes in `format`, by width, height and refresh rate; the 16-bit formats list the
// 32-bit modes, emulated.
std::vector<D3DDISPLAYMODEEX> D3D9DisplayModes(D3DFORMAT format);

bool D3D9CurrentDisplayMode(D3DDISPLAYMODEEX &mode);

} // namespace dxmt

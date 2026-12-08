/*
 * DirectDraw clippers. Behaviour follows Wine's ddraw (dlls/ddraw/clipper.c, LGPL-2.1-or-later,
 * Copyright 2000 Marcus Meissner, 2000 TransGaming Technologies Inc., 2006 Stefan Dösinger).
 */

#include "ddraw_log.hpp"
#include "ddraw_clipper.hpp"
#include "log/log.hpp"

namespace dxmt {

MTLDDrawClipper::MTLDDrawClipper(bool initialized) : initialized_(initialized) {}

MTLDDrawClipper::~MTLDDrawClipper() {
  if (list_)
    DeleteObject(list_);
}

HRGN
MTLDDrawClipper::region() const {
  if (window_) {
    HDC dc = GetDC(window_);
    if (!dc)
      return nullptr;
    HRGN rgn = CreateRectRgn(0, 0, 0, 0);
    // the window's visible region, in screen coordinates on NT
    if (GetRandomRgn(dc, rgn, SYSRGN) != 1) {
      DeleteObject(rgn);
      rgn = nullptr;
    }
    ReleaseDC(window_, dc);
    return rgn;
  }
  if (!list_)
    return nullptr;
  HRGN copy = CreateRectRgn(0, 0, 0, 0);
  CombineRgn(copy, list_, nullptr, RGN_COPY);
  return copy;
}

HRESULT STDMETHODCALLTYPE
MTLDDrawClipper::QueryInterface(REFIID riid, void **ppvObject) {
  return DDrawLogged("IDirectDrawClipper", 0, "QueryInterface", this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid != __uuidof(IUnknown) && riid != __uuidof(IDirectDrawClipper))
      return E_NOINTERFACE;
    AddRef();
    *ppvObject = static_cast<IDirectDrawClipper *>(this);
    return S_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLDDrawClipper::GetClipList(LPRECT lpRect, LPRGNDATA lpClipList, LPDWORD lpdwSize) {
  return DDrawLogged("IDirectDrawClipper", 0, "GetClipList", this, [&]() -> HRESULT {
    if (!lpdwSize)
      return DDERR_INVALIDPARAMS;
    HRGN rgn = region();
    if (!rgn)
      return window_ ? E_FAIL : DDERR_NOCLIPLIST;
    if (lpRect) {
      HRGN rect = CreateRectRgnIndirect(lpRect);
      CombineRgn(rgn, rgn, rect, RGN_AND);
      DeleteObject(rect);
    }
    *lpdwSize = GetRegionData(rgn, *lpdwSize, lpClipList);
    DeleteObject(rgn);
    return DD_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLDDrawClipper::GetHWnd(HWND *lphWnd) {
  return DDrawLogged("IDirectDrawClipper", 0, "GetHWnd", this, [&]() -> HRESULT {
    if (!lphWnd)
      return DDERR_INVALIDPARAMS;
    *lphWnd = window_;
    return DD_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLDDrawClipper::Initialize(LPDIRECTDRAW lpDD, DWORD dwFlags) {
  return DDrawLogged("IDirectDrawClipper", 0, "Initialize", this, [&]() -> HRESULT {
    if (initialized_)
      return DDERR_ALREADYINITIALIZED;
    initialized_ = true;
    return DD_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLDDrawClipper::IsClipListChanged(WINBOOL *lpbChanged) {
  return DDrawLogged("IDirectDrawClipper", 0, "IsClipListChanged", this, [&]() -> HRESULT {
    if (!lpbChanged)
      return DDERR_INVALIDPARAMS;
    *lpbChanged = FALSE;
    return DD_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLDDrawClipper::SetClipList(LPRGNDATA lpClipList, DWORD dwFlags) {
  return DDrawLogged("IDirectDrawClipper", 0, "SetClipList", this, [&]() -> HRESULT {
    if (window_)
      return DDERR_CLIPPERISUSINGHWND;
    if (list_)
      DeleteObject(list_);
    list_ = nullptr;
    if (lpClipList && !(list_ = ExtCreateRegion(nullptr, 0, lpClipList)))
      return E_FAIL;
    return DD_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLDDrawClipper::SetHWnd(DWORD dwFlags, HWND hWnd) {
  return DDrawLogged("IDirectDrawClipper", 0, "SetHWnd", this, [&]() -> HRESULT {
    if (dwFlags)
      return DDERR_INVALIDPARAMS;
    window_ = hWnd;
    return DD_OK;
  });
}

HRESULT
DDrawCreateClipper(DWORD flags, IDirectDrawClipper **ppClipper, bool initialized) {
  if (!ppClipper)
    return DDERR_INVALIDPARAMS;
  *ppClipper = new MTLDDrawClipper(initialized);
  return DD_OK;
}

} // namespace dxmt

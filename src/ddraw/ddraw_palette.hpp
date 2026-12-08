#pragma once

#include "com/com_object.hpp"
#include "ddraw_include.hpp"
#include <array>

namespace dxmt {

class MTLDDraw;

/*
 * A palette of 2, 4, 16 or 256 entries. A P8 surface reads its colours from the palette set on it;
 * the serial changes with every SetEntries, so a surface knows when to convert again.
 */
class MTLDDrawPalette final : public ComObjectWithInitialRef<IDirectDrawPalette> {
public:
  MTLDDrawPalette(MTLDDraw *ddraw, DWORD flags, unsigned size);
  ~MTLDDrawPalette();

  // The entries as RGB colours, 256 of them; unused ones are black.
  const PALETTEENTRY *
  colors() const {
    return colors_.data();
  }

  uint64_t
  serial() const {
    return serial_;
  }

  // Set while the palette is on a primary surface: its changes show at once.
  void
  setOnPrimary(bool on) {
    on_primary_ = on;
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;
  HRESULT STDMETHODCALLTYPE GetCaps(LPDWORD lpdwCaps) override;
  HRESULT STDMETHODCALLTYPE GetEntries(DWORD dwFlags, DWORD dwBase, DWORD dwNumEntries, LPPALETTEENTRY lpEntries) override;
  HRESULT STDMETHODCALLTYPE Initialize(LPDIRECTDRAW lpDD, DWORD dwFlags, LPPALETTEENTRY lpDDColorTable) override;
  HRESULT STDMETHODCALLTYPE SetEntries(DWORD dwFlags, DWORD dwStartingEntry, DWORD dwCount, LPPALETTEENTRY lpEntries) override;

private:
  MTLDDraw *ddraw_; // holds a reference
  DWORD flags_;
  unsigned size_;
  std::array<PALETTEENTRY, 256> colors_ = {};
  uint64_t serial_ = 0;
  bool on_primary_ = false;
};

// Makes a palette from `flags` (DDPCAPS_*) and its initial entries.
HRESULT DDrawCreatePalette(MTLDDraw *ddraw, DWORD flags, LPPALETTEENTRY entries, IDirectDrawPalette **ppPalette);

} // namespace dxmt

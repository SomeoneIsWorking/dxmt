#pragma once

#include "d3d9_device_child.hpp"
#include "dxmt_texture.hpp"
#include "rc/util_rc_ptr.hpp"
#include <vector>

namespace dxmt {

struct D3D9FormatInfo {
  WMTPixelFormat pixel_format;
  uint32_t bytes_per_pixel;
};

/* Milestone 1 handles the 32-bit BGRA formats only. */
bool D3D9LookupFormat(D3DFORMAT format, D3D9FormatInfo &info);

/*
 * A 2D surface. Two kinds for now:
 *  - GPU surfaces (back buffers, render targets) backed by a dxmt::Texture;
 *  - system-memory surfaces (D3DPOOL_SYSTEMMEM/SCRATCH offscreen plain
 *    surfaces) backed by CPU memory, used as GetRenderTargetData targets.
 */
class MTLD3D9Surface final : public MTLD3D9Resource<IDirect3DSurface9> {
public:
  MTLD3D9Surface(MTLD3D9Device *device, const D3DSURFACE_DESC &desc, Rc<Texture> &&texture, IUnknown *container);
  MTLD3D9Surface(MTLD3D9Device *device, const D3DSURFACE_DESC &desc, uint32_t pitch);

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  D3DRESOURCETYPE STDMETHODCALLTYPE
  GetType() override {
    return D3DRTYPE_SURFACE;
  }

  HRESULT STDMETHODCALLTYPE GetContainer(REFIID riid, void **ppContainer) override;
  HRESULT STDMETHODCALLTYPE GetDesc(D3DSURFACE_DESC *pDesc) override;
  HRESULT STDMETHODCALLTYPE LockRect(D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) override;
  HRESULT STDMETHODCALLTYPE UnlockRect() override;
  HRESULT STDMETHODCALLTYPE GetDC(HDC *phdc) override;
  HRESULT STDMETHODCALLTYPE ReleaseDC(HDC hdc) override;

  const D3DSURFACE_DESC &
  desc() const {
    return desc_;
  }

  /* null for system-memory surfaces */
  Rc<Texture>
  texture() const {
    return texture_;
  }

  uint8_t *
  sysmem() {
    return sysmem_.data();
  }

  uint32_t
  sysmemPitch() const {
    return pitch_;
  }

private:
  D3DSURFACE_DESC desc_;
  Rc<Texture> texture_;
  IUnknown *container_; // not referenced: the container owns this surface
  std::vector<uint8_t> sysmem_;
  uint32_t pitch_ = 0;
  bool locked_ = false;
};

/* Creates a GPU surface backed by a new dxmt::Texture. */
HRESULT D3D9CreateGpuSurface(
    MTLD3D9Device *device, UINT width, UINT height, D3DFORMAT format, DWORD usage, IUnknown *container,
    MTLD3D9Surface **ppSurface
);

} // namespace dxmt

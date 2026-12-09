#pragma once

#include "d3d9_device_child.hpp"
#include "d3d9_image.hpp"
#include "rc/util_rc_ptr.hpp"

namespace dxmt {

// A texture or swap chain that owns surfaces or volumes. Their references count on it, as in
// D3D9: a texture stays alive while any of its levels is referenced.
class D3D9SurfaceContainer {
public:
  virtual IUnknown *containerInterface() = 0;
  virtual void containerAddRefPrivate() = 0;
  virtual void containerReleasePrivate() = 0;
};

// A surface or volume: its references count on its container, or on itself when it has none.
template <typename Parent> class MTLD3D9Contained : public Parent {
public:
  template <typename... Args>
  MTLD3D9Contained(D3D9SurfaceContainer *container, Args &&...args) :
      Parent(std::forward<Args>(args)...),
      container_(container) {}

  ULONG STDMETHODCALLTYPE
  AddRef() override {
    if (container_)
      return container_->containerInterface()->AddRef();
    return Parent::AddRef();
  }

  ULONG STDMETHODCALLTYPE
  Release() override {
    if (container_)
      return container_->containerInterface()->Release();
    return Parent::Release();
  }

  void
  AddRefPrivate() {
    if (container_)
      return container_->containerAddRefPrivate();
    Parent::AddRefPrivate();
  }

  void
  ReleasePrivate() {
    if (container_)
      return container_->containerReleasePrivate();
    Parent::ReleasePrivate();
  }

  HRESULT STDMETHODCALLTYPE
  GetContainer(REFIID riid, void **ppContainer) override {
    if (!ppContainer)
      return D3DERR_INVALIDCALL;
    if (container_)
      return container_->containerInterface()->QueryInterface(riid, ppContainer);
    return D3D9DeviceAsInterface(this->device_)->QueryInterface(riid, ppContainer);
  }

protected:
  D3D9SurfaceContainer *container_;
};

// One level of one face of a D3D9Image. A standalone surface (render target, depth stencil,
// offscreen plain) has no container and counts its own references.
class MTLD3D9Surface final : public MTLD3D9Contained<MTLD3D9Resource<IDirect3DSurface9>> {
public:
  MTLD3D9Surface(MTLD3D9Device *device, Rc<D3D9Image> image, uint32_t subresource, D3D9SurfaceContainer *container);
  ~MTLD3D9Surface();

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  D3DRESOURCETYPE STDMETHODCALLTYPE
  GetType() override {
    return D3DRTYPE_SURFACE;
  }

  HRESULT STDMETHODCALLTYPE GetDesc(D3DSURFACE_DESC *pDesc) override;
  HRESULT STDMETHODCALLTYPE LockRect(D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) override;
  HRESULT STDMETHODCALLTYPE UnlockRect() override;
  HRESULT STDMETHODCALLTYPE GetDC(HDC *phdc) override;
  HRESULT STDMETHODCALLTYPE ReleaseDC(HDC hdc) override;

  D3DSURFACE_DESC desc() const;

  const Rc<D3D9Image> &
  image() const {
    return image_;
  }

  uint32_t
  subresource() const {
    return subresource_;
  }

  // null in system memory
  const Rc<Texture> &
  texture() const {
    return image_->texture();
  }

  TextureViewKey
  view() const {
    return image_->view(subresource_);
  }

  uint32_t
  width() const {
    return image_->width(image_->level(subresource_));
  }

  uint32_t
  height() const {
    return image_->height(image_->level(subresource_));
  }

private:
  Rc<D3D9Image> image_;
  uint32_t subresource_;
  HDC dc_ = nullptr;
  HBITMAP dc_bitmap_ = nullptr;
  HGDIOBJ dc_old_bitmap_ = nullptr;
  void *dc_bits_ = nullptr;
};

// Creates a standalone surface, returned with one reference for the caller, as D3D9CreateTexture does.
HRESULT D3D9CreateSurface(
    MTLD3D9Device *device, UINT width, UINT height, D3DFORMAT format, DWORD usage, D3DPOOL pool,
    MTLD3D9Surface **ppSurface
);

} // namespace dxmt

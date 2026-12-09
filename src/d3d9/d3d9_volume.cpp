#include "d3d9_volume.hpp"
#include "d3d9_device.hpp"

namespace dxmt {

MTLD3D9Volume::MTLD3D9Volume(
    MTLD3D9Device *device, Rc<D3D9Image> image, uint32_t subresource, D3D9SurfaceContainer *container
) :
    MTLD3D9Contained(container, device),
    image_(std::move(image)),
    subresource_(subresource) {}

HRESULT STDMETHODCALLTYPE
MTLD3D9Volume::QueryInterface(REFIID riid, void **ppvObject) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolume9", "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DVolume9)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

D3DVOLUME_DESC
MTLD3D9Volume::desc() const {
  auto &image = image_->desc();
  uint32_t level = image_->level(subresource_);
  D3DVOLUME_DESC desc = {};
  desc.Format = image.format;
  desc.Type = D3DRTYPE_VOLUME;
  desc.Usage = image.usage;
  desc.Pool = image.pool;
  desc.Width = image_->width(level);
  desc.Height = image_->height(level);
  desc.Depth = image_->depth(level);
  return desc;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Volume::GetDesc(D3DVOLUME_DESC *pDesc) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolume9", "GetDesc", 0, this, [&]() -> HRESULT {
    if (!pDesc)
      return D3DERR_INVALIDCALL;
    *pDesc = desc();
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Volume::LockBox(D3DLOCKED_BOX *pLockedVolume, const D3DBOX *pBox, DWORD Flags) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolume9", "LockBox", Flags, this, [&]() -> HRESULT {
    if (!pLockedVolume)
      return D3DERR_INVALIDCALL;
    return image_->lockBox(subresource_, pBox, Flags, *pLockedVolume);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Volume::UnlockBox() {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolume9", "UnlockBox", 0, this, [&]() -> HRESULT {
    return image_->unlock(subresource_);
  });
}

} // namespace dxmt

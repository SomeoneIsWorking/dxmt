#pragma once

#include "d3d9_surface.hpp"

namespace dxmt {

// One level of a volume texture's D3D9Image.
class MTLD3D9Volume final : public MTLD3D9Contained<MTLD3D9PrivateDataChild<IDirect3DVolume9>> {
public:
  MTLD3D9Volume(MTLD3D9Device *device, Rc<D3D9Image> image, uint32_t subresource, D3D9SurfaceContainer *container);

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;
  HRESULT STDMETHODCALLTYPE GetDesc(D3DVOLUME_DESC *pDesc) override;
  HRESULT STDMETHODCALLTYPE LockBox(D3DLOCKED_BOX *pLockedVolume, const D3DBOX *pBox, DWORD Flags) override;
  HRESULT STDMETHODCALLTYPE UnlockBox() override;

  D3DVOLUME_DESC desc() const;

private:
  Rc<D3D9Image> image_;
  uint32_t subresource_;
};

} // namespace dxmt

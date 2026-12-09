#pragma once

#include "d3d9_surface.hpp"
#include "d3d9_volume.hpp"
#include <memory>
#include <vector>

namespace dxmt {

// What the device needs from any bound texture, whatever its D3D9 interface.
class D3D9TextureCommon : public D3D9SurfaceContainer {
public:
  virtual ~D3D9TextureCommon() = default;

  const Rc<D3D9Image> &
  image() const {
    return image_;
  }

  // Brings generated mip levels up to date before the GPU samples the texture.
  void prepareForSampling(MTLD3D9Device *device);

  // The application or the GPU changed level 0 of an auto-generated mip chain.
  void
  markMipsStale() {
    mips_stale_ = autogen_mips_;
  }

  // Encodes Metal's mip generation for the whole chain.
  void generateMips(MTLD3D9Device *device);

protected:
  Rc<D3D9Image> image_;
  bool autogen_mips_ = false;
  bool mips_stale_ = false;
  DWORD lod_ = 0;
  D3DTEXTUREFILTERTYPE autogen_filter_ = D3DTEXF_LINEAR;
};

// A private reference to a bound texture: keeps it alive for the GPU after the application's
// last Release.
class D3D9TextureRef {
public:
  D3D9TextureRef() = default;
  D3D9TextureRef(const D3D9TextureRef &other) {
    reset(other.texture_, other.iface_);
  }
  D3D9TextureRef &
  operator=(const D3D9TextureRef &other) {
    reset(other.texture_, other.iface_);
    return *this;
  }
  ~D3D9TextureRef() {
    reset(nullptr, nullptr);
  }

  void
  reset(D3D9TextureCommon *texture, IDirect3DBaseTexture9 *iface) {
    if (texture)
      texture->containerAddRefPrivate();
    if (texture_)
      texture_->containerReleasePrivate();
    texture_ = texture;
    iface_ = iface;
  }

  D3D9TextureCommon *
  get() const {
    return texture_;
  }

  IDirect3DBaseTexture9 *
  iface() const {
    return iface_;
  }

private:
  D3D9TextureCommon *texture_ = nullptr;
  IDirect3DBaseTexture9 *iface_ = nullptr;
};

// The common part of IDirect3DTexture9, IDirect3DCubeTexture9 and IDirect3DVolumeTexture9: the
// image, its level surfaces or volumes (counting their references on the texture) and
// IDirect3DBaseTexture9.
template <typename Interface, typename Level>
class MTLD3D9TextureBase : public MTLD3D9Resource<Interface>, public D3D9TextureCommon {
public:
  MTLD3D9TextureBase(MTLD3D9Device *device, Rc<D3D9Image> image);
  ~MTLD3D9TextureBase();

  IUnknown *
  containerInterface() override {
    return this;
  }

  void
  containerAddRefPrivate() override {
    this->AddRefPrivate();
  }

  void
  containerReleasePrivate() override {
    this->ReleasePrivate();
  }

  DWORD STDMETHODCALLTYPE SetLOD(DWORD LODNew) override;
  DWORD STDMETHODCALLTYPE GetLOD() override;
  DWORD STDMETHODCALLTYPE GetLevelCount() override;
  HRESULT STDMETHODCALLTYPE SetAutoGenFilterType(D3DTEXTUREFILTERTYPE FilterType) override;
  D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE GetAutoGenFilterType() override;
  void STDMETHODCALLTYPE GenerateMipSubLevels() override;

protected:
  // The surface or volume of one level of one face, or null when out of range.
  Level *levelObject(UINT face, UINT level);

  template <typename Desc>
  HRESULT
  levelDesc(UINT level, Desc *pDesc) {
    auto l = levelObject(0, level);
    if (!l || !pDesc)
      return D3DERR_INVALIDCALL;
    *pDesc = l->desc();
    return D3D_OK;
  }

  // Hands out a level object with a reference for the caller.
  template <typename Out>
  HRESULT
  getLevel(UINT face, UINT level, Out **ppOut) {
    if (!ppOut)
      return D3DERR_INVALIDCALL;
    auto l = levelObject(face, level);
    *ppOut = l ? ref(l) : nullptr;
    return l ? D3D_OK : D3DERR_INVALIDCALL;
  }

  HRESULT lockLevel(UINT face, UINT level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags);
  HRESULT unlockLevel(UINT face, UINT level);

  // levels the application sees: one for an auto-generated chain
  uint32_t visible_levels_;
  std::vector<std::unique_ptr<Level>> levels_;
};

class MTLD3D9Texture2D final : public MTLD3D9TextureBase<IDirect3DTexture9, MTLD3D9Surface> {
public:
  using MTLD3D9TextureBase::MTLD3D9TextureBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  D3DRESOURCETYPE STDMETHODCALLTYPE
  GetType() override {
    return D3DRTYPE_TEXTURE;
  }

  HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT Level, D3DSURFACE_DESC *pDesc) override;
  HRESULT STDMETHODCALLTYPE GetSurfaceLevel(UINT Level, IDirect3DSurface9 **ppSurfaceLevel) override;
  HRESULT STDMETHODCALLTYPE LockRect(UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) override;
  HRESULT STDMETHODCALLTYPE UnlockRect(UINT Level) override;
  HRESULT STDMETHODCALLTYPE AddDirtyRect(const RECT *pDirtyRect) override;
};

class MTLD3D9TextureCube final : public MTLD3D9TextureBase<IDirect3DCubeTexture9, MTLD3D9Surface> {
public:
  using MTLD3D9TextureBase::MTLD3D9TextureBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  D3DRESOURCETYPE STDMETHODCALLTYPE
  GetType() override {
    return D3DRTYPE_CUBETEXTURE;
  }

  HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT Level, D3DSURFACE_DESC *pDesc) override;
  HRESULT STDMETHODCALLTYPE
  GetCubeMapSurface(D3DCUBEMAP_FACES FaceType, UINT Level, IDirect3DSurface9 **ppCubeMapSurface) override;
  HRESULT STDMETHODCALLTYPE LockRect(
      D3DCUBEMAP_FACES FaceType, UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags
  ) override;
  HRESULT STDMETHODCALLTYPE UnlockRect(D3DCUBEMAP_FACES FaceType, UINT Level) override;
  HRESULT STDMETHODCALLTYPE AddDirtyRect(D3DCUBEMAP_FACES FaceType, const RECT *pDirtyRect) override;
};

class MTLD3D9TextureVolume final : public MTLD3D9TextureBase<IDirect3DVolumeTexture9, MTLD3D9Volume> {
public:
  using MTLD3D9TextureBase::MTLD3D9TextureBase;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  D3DRESOURCETYPE STDMETHODCALLTYPE
  GetType() override {
    return D3DRTYPE_VOLUMETEXTURE;
  }

  HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT Level, D3DVOLUME_DESC *pDesc) override;
  HRESULT STDMETHODCALLTYPE GetVolumeLevel(UINT Level, IDirect3DVolume9 **ppVolumeLevel) override;
  HRESULT STDMETHODCALLTYPE
  LockBox(UINT Level, D3DLOCKED_BOX *pLockedVolume, const D3DBOX *pBox, DWORD Flags) override;
  HRESULT STDMETHODCALLTYPE UnlockBox(UINT Level) override;
  HRESULT STDMETHODCALLTYPE AddDirtyBox(const D3DBOX *pDirtyBox) override;
};

// The texture behind a D3D9 base texture interface this front end created, or null.
D3D9TextureCommon *D3D9GetTexture(IDirect3DBaseTexture9 *texture);

// Creates a 2D (faces 1) or cube (faces 6) texture.
HRESULT D3D9CreateTexture(
    MTLD3D9Device *device, UINT width, UINT height, UINT levels, uint32_t faces, DWORD usage, D3DFORMAT format,
    D3DPOOL pool, IDirect3DBaseTexture9 **ppTexture
);

// Creates a volume texture.
HRESULT D3D9CreateVolumeTexture(
    MTLD3D9Device *device, UINT width, UINT height, UINT depth, UINT levels, DWORD usage, D3DFORMAT format,
    D3DPOOL pool, IDirect3DVolumeTexture9 **ppTexture
);

} // namespace dxmt

#include "d3d9_texture.hpp"
#include "d3d9_device.hpp"

namespace dxmt {

void
D3D9TextureCommon::prepareForSampling(MTLD3D9Device *device) {
  if (mips_stale_)
    generateMips(device);
}

void
D3D9TextureCommon::generateMips(MTLD3D9Device *device) {
  mips_stale_ = false;
  auto &texture = image_->texture();
  if (!texture || image_->desc().levels < 2)
    return;
  auto &stream = device->stream();
  stream.endPass();
  stream.emit([texture](ArgumentEncodingContext &ctx) {
    ctx.startBlitPass();
    auto handle = ctx.access(texture, texture->fullView, ResourceAccess::ReadWrite).texture;
    auto &cmd = ctx.encodeBlitCommand<wmtcmd_blit_generate_mipmaps>();
    cmd.type = WMTBlitCommandGenerateMipmaps;
    cmd.texture = handle;
    ctx.endPass();
  });
  for (uint32_t sub = 0; sub < image_->subresourceCount(); sub++) {
    if (image_->level(sub))
      image_->gpuWrote(sub);
  }
}

template <typename Interface>
MTLD3D9TextureBase<Interface>::MTLD3D9TextureBase(MTLD3D9Device *device, Rc<D3D9Image> image) :
    MTLD3D9Resource<Interface>(device, image->desc().pool) {
  image_ = std::move(image);
  autogen_mips_ = image_->desc().usage & D3DUSAGE_AUTOGENMIPMAP;
  visible_levels_ = autogen_mips_ ? 1 : image_->desc().levels;
  surfaces_.resize(image_->subresourceCount());
  for (uint32_t sub = 0; sub < surfaces_.size(); sub++)
    surfaces_[sub] = std::make_unique<MTLD3D9Surface>(device, image_, sub, this);
}

template <typename Interface> MTLD3D9TextureBase<Interface>::~MTLD3D9TextureBase() = default;

template <typename Interface>
MTLD3D9Surface *
MTLD3D9TextureBase<Interface>::surface(UINT face, UINT level) {
  if (level >= visible_levels_ || face >= image_->desc().faces)
    return nullptr;
  return surfaces_[image_->subresource(face, level)].get();
}

template <typename Interface>
HRESULT
MTLD3D9TextureBase<Interface>::levelDesc(UINT level, D3DSURFACE_DESC *pDesc) {
  auto s = surface(0, level);
  if (!s || !pDesc)
    return D3DERR_INVALIDCALL;
  *pDesc = s->desc();
  return D3D_OK;
}

template <typename Interface>
HRESULT
MTLD3D9TextureBase<Interface>::lockLevel(
    UINT face, UINT level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags
) {
  auto s = surface(face, level);
  if (!s || !pLockedRect)
    return D3DERR_INVALIDCALL;
  return s->LockRect(pLockedRect, pRect, Flags);
}

template <typename Interface>
HRESULT
MTLD3D9TextureBase<Interface>::unlockLevel(UINT face, UINT level) {
  auto s = surface(face, level);
  if (!s)
    return D3DERR_INVALIDCALL;
  HRESULT hr = s->UnlockRect();
  if (SUCCEEDED(hr) && level == 0)
    markMipsStale();
  return hr;
}

template <typename Interface>
DWORD STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface>::SetLOD(DWORD LODNew) {
  DWORD old = lod_;
  if (this->pool_ == D3DPOOL_MANAGED)
    lod_ = std::min<DWORD>(LODNew, visible_levels_ - 1);
  return old;
}

template <typename Interface>
DWORD STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface>::GetLOD() {
  return lod_;
}

template <typename Interface>
DWORD STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface>::GetLevelCount() {
  return visible_levels_;
}

template <typename Interface>
HRESULT STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface>::SetAutoGenFilterType(D3DTEXTUREFILTERTYPE FilterType) {
  if (FilterType == D3DTEXF_NONE)
    return D3DERR_INVALIDCALL;
  autogen_filter_ = FilterType;
  return D3D_OK;
}

template <typename Interface>
D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface>::GetAutoGenFilterType() {
  return autogen_filter_;
}

template <typename Interface>
void STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface>::GenerateMipSubLevels() {
  if (autogen_mips_)
    generateMips(this->device_);
}

template class MTLD3D9TextureBase<IDirect3DTexture9>;
template class MTLD3D9TextureBase<IDirect3DCubeTexture9>;

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::QueryInterface(REFIID riid, void **ppvObject) {
  if (!ppvObject)
    return E_POINTER;
  *ppvObject = nullptr;
  if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) ||
      riid == __uuidof(IDirect3DBaseTexture9) || riid == __uuidof(IDirect3DTexture9)) {
    *ppvObject = ref(this);
    return S_OK;
  }
  return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::GetLevelDesc(UINT Level, D3DSURFACE_DESC *pDesc) {
  return levelDesc(Level, pDesc);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::GetSurfaceLevel(UINT Level, IDirect3DSurface9 **ppSurfaceLevel) {
  if (!ppSurfaceLevel)
    return D3DERR_INVALIDCALL;
  auto s = surface(0, Level);
  *ppSurfaceLevel = s ? ref(s) : nullptr;
  return s ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::LockRect(UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) {
  return lockLevel(0, Level, pLockedRect, pRect, Flags);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::UnlockRect(UINT Level) {
  return unlockLevel(0, Level);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::AddDirtyRect(const RECT *pDirtyRect) {
  // Every unlock uploads what it locked, so there is nothing left to track.
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::QueryInterface(REFIID riid, void **ppvObject) {
  if (!ppvObject)
    return E_POINTER;
  *ppvObject = nullptr;
  if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) ||
      riid == __uuidof(IDirect3DBaseTexture9) || riid == __uuidof(IDirect3DCubeTexture9)) {
    *ppvObject = ref(this);
    return S_OK;
  }
  return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::GetLevelDesc(UINT Level, D3DSURFACE_DESC *pDesc) {
  return levelDesc(Level, pDesc);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::GetCubeMapSurface(D3DCUBEMAP_FACES FaceType, UINT Level, IDirect3DSurface9 **ppCubeMapSurface) {
  if (!ppCubeMapSurface)
    return D3DERR_INVALIDCALL;
  auto s = surface(UINT(FaceType), Level);
  *ppCubeMapSurface = s ? ref(s) : nullptr;
  return s ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::LockRect(
    D3DCUBEMAP_FACES FaceType, UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags
) {
  return lockLevel(UINT(FaceType), Level, pLockedRect, pRect, Flags);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::UnlockRect(D3DCUBEMAP_FACES FaceType, UINT Level) {
  return unlockLevel(UINT(FaceType), Level);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::AddDirtyRect(D3DCUBEMAP_FACES FaceType, const RECT *pDirtyRect) {
  return D3D_OK;
}

D3D9TextureCommon *
D3D9GetTexture(IDirect3DBaseTexture9 *texture) {
  if (!texture)
    return nullptr;
  switch (texture->GetType()) {
  case D3DRTYPE_TEXTURE:
    return static_cast<MTLD3D9Texture2D *>(static_cast<IDirect3DTexture9 *>(texture));
  case D3DRTYPE_CUBETEXTURE:
    return static_cast<MTLD3D9TextureCube *>(static_cast<IDirect3DCubeTexture9 *>(texture));
  default:
    return nullptr;
  }
}

HRESULT
D3D9CreateTexture(
    MTLD3D9Device *device, UINT width, UINT height, UINT levels, uint32_t faces, DWORD usage, D3DFORMAT format,
    D3DPOOL pool, IDirect3DBaseTexture9 **ppTexture
) {
  *ppTexture = nullptr;
  if (usage & D3DUSAGE_AUTOGENMIPMAP) {
    if (levels > 1 || pool == D3DPOOL_SYSTEMMEM)
      return D3DERR_INVALIDCALL;
    levels = 0;
  }
  Rc<D3D9Image> image;
  HRESULT hr = D3D9Image::create(device, {format, pool, usage, width, height, levels, faces}, image);
  if (FAILED(hr))
    return hr;
  if (faces == 6)
    *ppTexture = ref(new MTLD3D9TextureCube(device, std::move(image)));
  else
    *ppTexture = ref(new MTLD3D9Texture2D(device, std::move(image)));
  return D3D_OK;
}

} // namespace dxmt

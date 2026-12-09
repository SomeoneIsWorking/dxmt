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

template <typename Interface, typename Level>
MTLD3D9TextureBase<Interface, Level>::MTLD3D9TextureBase(MTLD3D9Device *device, Rc<D3D9Image> image) :
    MTLD3D9Resource<Interface>(device, image->desc().pool) {
  image_ = std::move(image);
  autogen_mips_ = image_->desc().usage & D3DUSAGE_AUTOGENMIPMAP;
  visible_levels_ = autogen_mips_ ? 1 : image_->desc().levels;
  levels_.resize(image_->subresourceCount());
  for (uint32_t sub = 0; sub < levels_.size(); sub++)
    levels_[sub] = std::make_unique<Level>(device, image_, sub, this);
}

template <typename Interface, typename Level> MTLD3D9TextureBase<Interface, Level>::~MTLD3D9TextureBase() = default;

template <typename Interface, typename Level>
Level *
MTLD3D9TextureBase<Interface, Level>::levelObject(UINT face, UINT level) {
  if (level >= visible_levels_ || face >= image_->desc().faces)
    return nullptr;
  return levels_[image_->subresource(face, level)].get();
}

template <typename Interface, typename Level>
HRESULT
MTLD3D9TextureBase<Interface, Level>::lockLevel(
    UINT face, UINT level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags
) {
  if (!levelObject(face, level) || !pLockedRect)
    return D3DERR_INVALIDCALL;
  return image_->lock(image_->subresource(face, level), pRect, Flags, *pLockedRect);
}

template <typename Interface, typename Level>
HRESULT
MTLD3D9TextureBase<Interface, Level>::unlockLevel(UINT face, UINT level) {
  if (!levelObject(face, level))
    return D3DERR_INVALIDCALL;
  HRESULT hr = image_->unlock(image_->subresource(face, level));
  if (SUCCEEDED(hr) && level == 0)
    markMipsStale();
  return hr;
}

template <typename Interface, typename Level>
DWORD STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface, Level>::SetLOD(DWORD LODNew) {
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "SetLOD", 0, this, [&]() -> DWORD {
    DWORD old = lod_;
    if (this->pool_ == D3DPOOL_MANAGED)
      lod_ = std::min<DWORD>(LODNew, visible_levels_ - 1);
    return old;
  });
}

template <typename Interface, typename Level>
DWORD STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface, Level>::GetLOD() {
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "GetLOD", 0, this, [&]() -> DWORD {
    return lod_;
  });
}

template <typename Interface, typename Level>
DWORD STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface, Level>::GetLevelCount() {
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "GetLevelCount", 0, this, [&]() -> DWORD {
    return visible_levels_;
  });
}

template <typename Interface, typename Level>
HRESULT STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface, Level>::SetAutoGenFilterType(D3DTEXTUREFILTERTYPE FilterType) {
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "SetAutoGenFilterType", 0, this, [&]() -> HRESULT {
    if (FilterType == D3DTEXF_NONE)
      return D3DERR_INVALIDCALL;
    autogen_filter_ = FilterType;
    return D3D_OK;
  });
}

template <typename Interface, typename Level>
D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface, Level>::GetAutoGenFilterType() {
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "GetAutoGenFilterType", 0, this, [&]() -> D3DTEXTUREFILTERTYPE {
    return autogen_filter_;
  });
}

template <typename Interface, typename Level>
void STDMETHODCALLTYPE
MTLD3D9TextureBase<Interface, Level>::GenerateMipSubLevels() {
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "GenerateMipSubLevels", 0, this, [&]() {
    if (autogen_mips_)
      generateMips(this->device_);
  });
}

template class MTLD3D9TextureBase<IDirect3DTexture9, MTLD3D9Surface>;
template class MTLD3D9TextureBase<IDirect3DCubeTexture9, MTLD3D9Surface>;
template class MTLD3D9TextureBase<IDirect3DVolumeTexture9, MTLD3D9Volume>;

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::QueryInterface(REFIID riid, void **ppvObject) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DTexture9", "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) ||
        riid == __uuidof(IDirect3DBaseTexture9) || riid == __uuidof(IDirect3DTexture9)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::GetLevelDesc(UINT Level, D3DSURFACE_DESC *pDesc) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DTexture9", "GetLevelDesc", 0, this, [&]() -> HRESULT {
    return levelDesc(Level, pDesc);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::GetSurfaceLevel(UINT Level, IDirect3DSurface9 **ppSurfaceLevel) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DTexture9", "GetSurfaceLevel", 0, this, [&]() -> HRESULT {
    return getLevel(0, Level, ppSurfaceLevel);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::LockRect(UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DTexture9", "LockRect", Flags, this, [&]() -> HRESULT {
    return lockLevel(0, Level, pLockedRect, pRect, Flags);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::UnlockRect(UINT Level) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DTexture9", "UnlockRect", 0, this, [&]() -> HRESULT {
    return unlockLevel(0, Level);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Texture2D::AddDirtyRect(const RECT *pDirtyRect) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DTexture9", "AddDirtyRect", 0, this, [&]() -> HRESULT {
    // Every unlock uploads what it locked, so there is nothing left to track.
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::QueryInterface(REFIID riid, void **ppvObject) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DCubeTexture9", "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) ||
        riid == __uuidof(IDirect3DBaseTexture9) || riid == __uuidof(IDirect3DCubeTexture9)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::GetLevelDesc(UINT Level, D3DSURFACE_DESC *pDesc) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DCubeTexture9", "GetLevelDesc", 0, this, [&]() -> HRESULT {
    return levelDesc(Level, pDesc);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::GetCubeMapSurface(D3DCUBEMAP_FACES FaceType, UINT Level, IDirect3DSurface9 **ppCubeMapSurface) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DCubeTexture9", "GetCubeMapSurface", 0, this, [&]() -> HRESULT {
    return getLevel(UINT(FaceType), Level, ppCubeMapSurface);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::LockRect(
    D3DCUBEMAP_FACES FaceType, UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags
) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DCubeTexture9", "LockRect", Flags, this, [&]() -> HRESULT {
    return lockLevel(UINT(FaceType), Level, pLockedRect, pRect, Flags);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::UnlockRect(D3DCUBEMAP_FACES FaceType, UINT Level) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DCubeTexture9", "UnlockRect", 0, this, [&]() -> HRESULT {
    return unlockLevel(UINT(FaceType), Level);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureCube::AddDirtyRect(D3DCUBEMAP_FACES FaceType, const RECT *pDirtyRect) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DCubeTexture9", "AddDirtyRect", 0, this, [&]() -> HRESULT {
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureVolume::QueryInterface(REFIID riid, void **ppvObject) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolumeTexture9", "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) ||
        riid == __uuidof(IDirect3DBaseTexture9) || riid == __uuidof(IDirect3DVolumeTexture9)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureVolume::GetLevelDesc(UINT Level, D3DVOLUME_DESC *pDesc) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolumeTexture9", "GetLevelDesc", 0, this, [&]() -> HRESULT {
    return levelDesc(Level, pDesc);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureVolume::GetVolumeLevel(UINT Level, IDirect3DVolume9 **ppVolumeLevel) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolumeTexture9", "GetVolumeLevel", 0, this, [&]() -> HRESULT {
    return getLevel(0, Level, ppVolumeLevel);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureVolume::LockBox(UINT Level, D3DLOCKED_BOX *pLockedVolume, const D3DBOX *pBox, DWORD Flags) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolumeTexture9", "LockBox", Flags, this, [&]() -> HRESULT {
    if (!levelObject(0, Level) || !pLockedVolume)
      return D3DERR_INVALIDCALL;
    return image_->lockBox(image_->subresource(0, Level), pBox, Flags, *pLockedVolume);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureVolume::UnlockBox(UINT Level) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolumeTexture9", "UnlockBox", 0, this, [&]() -> HRESULT {
    return unlockLevel(0, Level);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9TextureVolume::AddDirtyBox(const D3DBOX *pDirtyBox) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVolumeTexture9", "AddDirtyBox", 0, this, [&]() -> HRESULT {
    return D3D_OK;
  });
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
  case D3DRTYPE_VOLUMETEXTURE:
    return static_cast<MTLD3D9TextureVolume *>(static_cast<IDirect3DVolumeTexture9 *>(texture));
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

HRESULT
D3D9CreateVolumeTexture(
    MTLD3D9Device *device, UINT width, UINT height, UINT depth, UINT levels, DWORD usage, D3DFORMAT format,
    D3DPOOL pool, IDirect3DVolumeTexture9 **ppTexture
) {
  *ppTexture = nullptr;
  if (usage & (D3DUSAGE_AUTOGENMIPMAP | D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL) || !depth)
    return D3DERR_INVALIDCALL;
  Rc<D3D9Image> image;
  D3D9Image::Desc desc = {format, pool, usage, width, height, levels, 1, depth, true};
  HRESULT hr = D3D9Image::create(device, desc, image);
  if (FAILED(hr))
    return hr;
  *ppTexture = ref(new MTLD3D9TextureVolume(device, std::move(image)));
  return D3D_OK;
}

} // namespace dxmt

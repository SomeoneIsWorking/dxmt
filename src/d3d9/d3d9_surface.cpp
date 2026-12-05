#include "d3d9_surface.hpp"
#include "d3d9_device.hpp"

namespace dxmt {

bool
D3D9LookupFormat(D3DFORMAT format, D3D9FormatInfo &info) {
  switch (format) {
  case D3DFMT_X8R8G8B8:
  case D3DFMT_A8R8G8B8:
    info = {WMTPixelFormatBGRA8Unorm, 4};
    return true;
  default:
    return false;
  }
}

MTLD3D9Surface::MTLD3D9Surface(
    MTLD3D9Device *device, const D3DSURFACE_DESC &desc, Rc<Texture> &&texture, IUnknown *container
) :
    MTLD3D9Resource(device, desc.Pool),
    desc_(desc),
    texture_(std::move(texture)),
    container_(container) {}

MTLD3D9Surface::MTLD3D9Surface(MTLD3D9Device *device, const D3DSURFACE_DESC &desc, uint32_t pitch) :
    MTLD3D9Resource(device, desc.Pool),
    desc_(desc),
    container_(nullptr),
    sysmem_(size_t(pitch) * desc.Height),
    pitch_(pitch) {}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::QueryInterface(REFIID riid, void **ppvObject) {
  if (!ppvObject)
    return E_POINTER;
  *ppvObject = nullptr;
  if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) || riid == __uuidof(IDirect3DSurface9)) {
    *ppvObject = ref(this);
    return S_OK;
  }
  return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::GetContainer(REFIID riid, void **ppContainer) {
  if (!ppContainer)
    return D3DERR_INVALIDCALL;
  if (container_)
    return container_->QueryInterface(riid, ppContainer);
  return D3D9DeviceAsInterface(device_)->QueryInterface(riid, ppContainer);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::GetDesc(D3DSURFACE_DESC *pDesc) {
  if (!pDesc)
    return D3DERR_INVALIDCALL;
  *pDesc = desc_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::LockRect(D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) {
  if (!pLockedRect)
    return D3DERR_INVALIDCALL;
  pLockedRect->pBits = nullptr;
  pLockedRect->Pitch = 0;
  if (texture_) {
    // GPU surfaces aren't lockable yet; read them back with GetRenderTargetData.
    D3D9_STUB_LOG();
    return D3DERR_INVALIDCALL;
  }
  if (locked_)
    return D3DERR_INVALIDCALL;
  D3D9FormatInfo info;
  D3D9LookupFormat(desc_.Format, info);
  size_t offset = 0;
  if (pRect)
    offset = size_t(pRect->top) * pitch_ + size_t(pRect->left) * info.bytes_per_pixel;
  pLockedRect->pBits = sysmem_.data() + offset;
  pLockedRect->Pitch = pitch_;
  locked_ = true;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::UnlockRect() {
  if (!locked_)
    return D3DERR_INVALIDCALL;
  locked_ = false;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::GetDC(HDC *phdc) {
  D3D9_STUB_LOG();
  if (phdc)
    *phdc = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::ReleaseDC(HDC hdc) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT
D3D9CreateGpuSurface(
    MTLD3D9Device *device, UINT width, UINT height, D3DFORMAT format, DWORD usage, IUnknown *container,
    MTLD3D9Surface **ppSurface
) {
  *ppSurface = nullptr;
  D3D9FormatInfo format_info;
  if (!D3D9LookupFormat(format, format_info) || !width || !height)
    return D3DERR_INVALIDCALL;

  WMTTextureInfo info = {};
  info.pixel_format = format_info.pixel_format;
  info.width = width;
  info.height = height;
  info.depth = 1;
  info.array_length = 1;
  info.type = WMTTextureType2D;
  info.mipmap_level_count = 1;
  info.sample_count = 1;
  info.usage = WMTTextureUsage(WMTTextureUsageShaderRead | WMTTextureUsageRenderTarget);
  info.options = WMTResourceStorageModePrivate;

  auto texture = Rc<Texture>(new Texture(info, device->mtlDevice()));
  Flags<TextureAllocationFlag> flags;
  flags.set(TextureAllocationFlag::GpuPrivate);
  auto _ = texture->rename(texture->allocate(flags));
  device->queue().initializer.initWithZero(texture.ptr(), texture->current(), 0, 0);

  D3DSURFACE_DESC desc = {};
  desc.Format = format;
  desc.Type = D3DRTYPE_SURFACE;
  desc.Usage = usage;
  desc.Pool = D3DPOOL_DEFAULT;
  desc.MultiSampleType = D3DMULTISAMPLE_NONE;
  desc.MultiSampleQuality = 0;
  desc.Width = width;
  desc.Height = height;

  *ppSurface = new MTLD3D9Surface(device, desc, std::move(texture), container);
  return D3D_OK;
}

} // namespace dxmt

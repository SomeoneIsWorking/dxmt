#include "d3d9_surface.hpp"
#include "d3d9_device.hpp"
#include <cstring>

namespace dxmt {

MTLD3D9Surface::MTLD3D9Surface(
    MTLD3D9Device *device, Rc<D3D9Image> image, uint32_t subresource, D3D9SurfaceContainer *container
) :
    MTLD3D9Resource(device, image->desc().pool),
    image_(std::move(image)),
    subresource_(subresource),
    container_(container) {}

MTLD3D9Surface::~MTLD3D9Surface() {
  if (dc_) {
    SelectObject(dc_, dc_old_bitmap_);
    DeleteObject(dc_bitmap_);
    DeleteDC(dc_);
  }
}

ULONG STDMETHODCALLTYPE
MTLD3D9Surface::AddRef() {
  if (container_)
    return container_->containerInterface()->AddRef();
  return MTLD3D9Resource::AddRef();
}

ULONG STDMETHODCALLTYPE
MTLD3D9Surface::Release() {
  if (container_)
    return container_->containerInterface()->Release();
  return MTLD3D9Resource::Release();
}

void
MTLD3D9Surface::AddRefPrivate() {
  if (container_)
    return container_->containerAddRefPrivate();
  MTLD3D9Resource::AddRefPrivate();
}

void
MTLD3D9Surface::ReleasePrivate() {
  if (container_)
    return container_->containerReleasePrivate();
  MTLD3D9Resource::ReleasePrivate();
}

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
    return container_->containerInterface()->QueryInterface(riid, ppContainer);
  return D3D9DeviceAsInterface(device_)->QueryInterface(riid, ppContainer);
}

D3DSURFACE_DESC
MTLD3D9Surface::desc() const {
  auto &image = image_->desc();
  D3DSURFACE_DESC desc = {};
  desc.Format = image.format;
  desc.Type = D3DRTYPE_SURFACE;
  desc.Usage = image.usage;
  desc.Pool = image.pool;
  desc.MultiSampleType = D3DMULTISAMPLE_NONE;
  desc.MultiSampleQuality = 0;
  desc.Width = width();
  desc.Height = height();
  return desc;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::GetDesc(D3DSURFACE_DESC *pDesc) {
  if (!pDesc)
    return D3DERR_INVALIDCALL;
  *pDesc = desc();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::LockRect(D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) {
  if (!pLockedRect)
    return D3DERR_INVALIDCALL;
  return image_->lock(subresource_, pRect, Flags, *pLockedRect);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::UnlockRect() {
  return image_->unlock(subresource_);
}

// Fills a DIB header for a format GDI can draw into; false if it can't.
static bool
DibInfoForFormat(D3DFORMAT format, uint32_t width, uint32_t height, BITMAPINFO *info) {
  auto &header = info->bmiHeader;
  header = {};
  header.biSize = sizeof(header);
  header.biWidth = LONG(width);
  header.biHeight = -LONG(height); // top-down, like the surface
  header.biPlanes = 1;
  switch (format) {
  case D3DFMT_A8R8G8B8:
  case D3DFMT_X8R8G8B8:
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    return true;
  case D3DFMT_A1R5G5B5:
  case D3DFMT_X1R5G5B5:
    header.biBitCount = 16;
    header.biCompression = BI_RGB;
    return true;
  case D3DFMT_R5G6B5: {
    header.biBitCount = 16;
    header.biCompression = BI_BITFIELDS;
    auto masks = reinterpret_cast<DWORD *>(info->bmiColors);
    masks[0] = 0xf800;
    masks[1] = 0x07e0;
    masks[2] = 0x001f;
    return true;
  }
  default:
    return false;
  }
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::GetDC(HDC *phdc) {
  if (!phdc)
    return D3DERR_INVALIDCALL;
  *phdc = nullptr;
  if (image_->locked(subresource_))
    return D3DERR_INVALIDCALL;

  struct {
    BITMAPINFO info;
    DWORD masks[3];
  } dib;
  if (!DibInfoForFormat(image_->desc().format, width(), height(), &dib.info))
    return D3DERR_INVALIDCALL;

  D3DLOCKED_RECT locked;
  HRESULT hr = image_->lock(subresource_, nullptr, 0, locked);
  if (FAILED(hr))
    return hr;

  if (!dc_) {
    dc_ = CreateCompatibleDC(nullptr);
    dc_bitmap_ = CreateDIBSection(dc_, &dib.info, DIB_RGB_COLORS, &dc_bits_, nullptr, 0);
    if (!dc_ || !dc_bitmap_) {
      if (dc_bitmap_)
        DeleteObject(dc_bitmap_);
      if (dc_)
        DeleteDC(dc_);
      dc_ = nullptr;
      dc_bitmap_ = nullptr;
      image_->unlock(subresource_);
      return D3DERR_INVALIDCALL;
    }
    dc_old_bitmap_ = SelectObject(dc_, dc_bitmap_);
  }

  uint32_t row_bytes = width() * image_->format().bytes_per_element;
  uint32_t dib_pitch = (row_bytes + 3) & ~3u;
  for (uint32_t y = 0; y < height(); y++)
    std::memcpy(
        static_cast<uint8_t *>(dc_bits_) + size_t(y) * dib_pitch,
        static_cast<uint8_t *>(locked.pBits) + size_t(y) * locked.Pitch, row_bytes
    );
  *phdc = dc_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Surface::ReleaseDC(HDC hdc) {
  if (!dc_ || hdc != dc_ || !image_->locked(subresource_))
    return D3DERR_INVALIDCALL;
  GdiFlush();
  D3DLOCKED_RECT locked;
  uint8_t *data;
  uint32_t pitch;
  HRESULT hr = image_->cpuData(subresource_, data, pitch);
  if (FAILED(hr))
    return hr;
  locked.pBits = data;
  locked.Pitch = INT(pitch);
  uint32_t row_bytes = width() * image_->format().bytes_per_element;
  uint32_t dib_pitch = (row_bytes + 3) & ~3u;
  for (uint32_t y = 0; y < height(); y++)
    std::memcpy(
        static_cast<uint8_t *>(locked.pBits) + size_t(y) * locked.Pitch,
        static_cast<uint8_t *>(dc_bits_) + size_t(y) * dib_pitch, row_bytes
    );
  return image_->unlock(subresource_);
}

HRESULT
D3D9CreateSurface(
    MTLD3D9Device *device, UINT width, UINT height, D3DFORMAT format, DWORD usage, D3DPOOL pool,
    MTLD3D9Surface **ppSurface
) {
  *ppSurface = nullptr;
  Rc<D3D9Image> image;
  HRESULT hr = D3D9Image::create(device, {format, pool, usage, width, height, 1, 1}, image);
  if (FAILED(hr))
    return hr;
  *ppSurface = ref(new MTLD3D9Surface(device, std::move(image), 0, nullptr));
  return D3D_OK;
}

} // namespace dxmt

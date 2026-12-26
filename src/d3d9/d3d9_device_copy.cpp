#include "d3d9_device.hpp"
#include <algorithm>
#include <cstring>

namespace dxmt {

namespace {

RECT
RectOrBounds(const RECT *rect, const MTLD3D9Surface &surface) {
  return rect ? *rect : RECT{0, 0, LONG(surface.width()), LONG(surface.height())};
}

bool
RectInside(const RECT &r, uint32_t width, uint32_t height) {
  return r.left >= 0 && r.top >= 0 && r.left < r.right && r.top < r.bottom && r.right <= LONG(width) &&
         r.bottom <= LONG(height);
}

} // namespace

HRESULT
MTLD3D9Device::copyRect(MTLD3D9Surface *src, const RECT &rect, MTLD3D9Surface *dst, POINT at) {
  uint32_t w = rect.right - rect.left, h = rect.bottom - rect.top;
  if (src->texture() && dst->texture()) {
    stream_->endPass();
    stream_->emit([src_texture = src->texture(), dst_texture = dst->texture(), src_level = src->image()->level(src->subresource()),
                   src_slice = src->image()->face(src->subresource()), dst_level = dst->image()->level(dst->subresource()),
                   dst_slice = dst->image()->face(dst->subresource()), rect, at, w, h](ArgumentEncodingContext &ctx) {
      ctx.startBlitPass();
      auto from = ctx.access(src_texture, src_level, src_slice, ResourceAccess::Read);
      auto to = ctx.access(dst_texture, dst_level, dst_slice, ResourceAccess::Write);
      auto &cmd = ctx.encodeBlitCommand<wmtcmd_blit_copy_from_texture_to_texture>();
      cmd.type = WMTBlitCommandCopyFromTextureToTexture;
      cmd.src = from;
      cmd.src_slice = src_slice;
      cmd.src_level = src_level;
      cmd.src_origin = {uint64_t(rect.left), uint64_t(rect.top), 0};
      cmd.src_size = {w, h, 1};
      cmd.dst = to;
      cmd.dst_slice = dst_slice;
      cmd.dst_level = dst_level;
      cmd.dst_origin = {uint64_t(at.x), uint64_t(at.y), 0};
      ctx.endPass();
    });
    dst->image()->gpuWrote(dst->subresource());
    return D3D_OK;
  }

  auto &format = src->image()->format();
  if (src->texture() && !src->image()->cpuValid(src->subresource())) {
    // GPU to CPU (GetRenderTargetData): read the rectangle straight into the destination's copy.
    uint8_t *dst_data;
    uint32_t dst_pitch;
    HRESULT hr = dst->image()->cpuData(dst->subresource(), dst_data, dst_pitch);
    if (FAILED(hr))
      return hr;
    dst_data += size_t(D3D9RowCount(format, at.y)) * dst_pitch + D3D9RowBytes(format, at.x);
    return src->image()->readRect(src->subresource(), rect, 0, dst_data, dst_pitch);
  }

  uint8_t *src_data;
  uint32_t src_pitch;
  HRESULT hr = src->image()->cpuData(src->subresource(), src_data, src_pitch);
  if (FAILED(hr))
    return hr;
  src_data += size_t(D3D9RowCount(format, rect.top)) * src_pitch + D3D9RowBytes(format, rect.left);
  if (dst->texture()) {
    RECT dst_rect = {at.x, at.y, LONG(at.x + w), LONG(at.y + h)};
    dst->image()->uploadRows(dst->subresource(), dst_rect, src_data, src_pitch);
    dst->image()->gpuWrote(dst->subresource());
    return D3D_OK;
  }

  uint8_t *dst_data;
  uint32_t dst_pitch;
  hr = dst->image()->cpuData(dst->subresource(), dst_data, dst_pitch);
  if (FAILED(hr))
    return hr;
  dst_data += size_t(D3D9RowCount(format, at.y)) * dst_pitch + D3D9RowBytes(format, at.x);
  uint32_t row_bytes = D3D9RowBytes(format, w);
  uint32_t rows = D3D9RowCount(format, h);
  for (uint32_t y = 0; y < rows; y++)
    std::memcpy(dst_data + size_t(y) * dst_pitch, src_data + size_t(y) * src_pitch, row_bytes);
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::UpdateSurface(
    IDirect3DSurface9 *pSourceSurface, const RECT *pSourceRect, IDirect3DSurface9 *pDestinationSurface,
    const POINT *pDestPoint
) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "UpdateSurface", 0, this, [&]() -> HRESULT {
    auto src = static_cast<MTLD3D9Surface *>(pSourceSurface);
    auto dst = static_cast<MTLD3D9Surface *>(pDestinationSurface);
    if (!src || !dst || src->texture() || !dst->texture())
      return D3DERR_INVALIDCALL;
    if (src->image()->desc().format != dst->image()->desc().format)
      return D3DERR_INVALIDCALL;
    RECT src_rect = RectOrBounds(pSourceRect, *src);
    POINT at = pDestPoint ? *pDestPoint : POINT{0, 0};
    RECT dst_rect = {at.x, at.y, at.x + (src_rect.right - src_rect.left), at.y + (src_rect.bottom - src_rect.top)};
    if (!RectInside(src_rect, src->width(), src->height()) || !RectInside(dst_rect, dst->width(), dst->height()))
      return D3DERR_INVALIDCALL;
    call_log_.copy("UpdateSurface", src, src_rect, dst, dst_rect);
    return copyRect(src, src_rect, dst, at);
  });
}

HRESULT
MTLD3D9Device::copyRects(
    MTLD3D9Surface *src, const RECT *src_rects, UINT count, MTLD3D9Surface *dst, const POINT *dst_points
) {
  auto &format = src->image()->format();
  if (src->image()->desc().format != dst->image()->desc().format || format.depth)
    return D3DERR_INVALIDCALL;

  // No rectangles copy the whole source to the origin, cut to the destination only when no points are given either.
  RECT whole = {0, 0, LONG(src->width()), LONG(src->height())};
  POINT origin = {0, 0};
  if (!src_rects) {
    if (!dst_points) {
      whole.right = std::min(whole.right, LONG(dst->width()));
      whole.bottom = std::min(whole.bottom, LONG(dst->height()));
    }
    count = 1;
    src_rects = &whole;
    dst_points = &origin;
  }

  LONG align = format.block ? 4 : 1;
  auto point = [&](UINT i) { return dst_points ? dst_points[i] : POINT{src_rects[i].left, src_rects[i].top}; };
  for (UINT i = 0; i < count; i++) {
    const RECT &r = src_rects[i];
    POINT at = point(i);
    RECT dst_rect = {at.x, at.y, at.x + (r.right - r.left), at.y + (r.bottom - r.top)};
    if (!RectInside(r, src->width(), src->height()) || !RectInside(dst_rect, dst->width(), dst->height()) ||
        r.left % align || r.top % align || r.right % align || r.bottom % align || at.x % align || at.y % align)
      return D3DERR_INVALIDCALL;
  }
  for (UINT i = 0; i < count; i++) {
    HRESULT hr = copyRect(src, src_rects[i], dst, point(i));
    if (FAILED(hr))
      return hr;
  }
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::UpdateTexture(IDirect3DBaseTexture9 *pSourceTexture, IDirect3DBaseTexture9 *pDestinationTexture) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "UpdateTexture", 0, this, [&]() -> HRESULT {
    auto src = D3D9GetTexture(pSourceTexture);
    auto dst = D3D9GetTexture(pDestinationTexture);
    if (!src || !dst || pSourceTexture->GetType() != pDestinationTexture->GetType())
      return D3DERR_INVALIDCALL;
    auto &src_image = *src->image();
    auto &dst_image = *dst->image();
    if (src_image.texture() || !dst_image.texture() || src_image.desc().format != dst_image.desc().format)
      return D3DERR_INVALIDCALL;

    // Levels pair up by size: the source may have more levels than the destination.
    uint32_t dst_levels = pDestinationTexture->GetLevelCount();
    for (uint32_t face = 0; face < dst_image.desc().faces; face++) {
      for (uint32_t level = 0; level < dst_levels; level++) {
        uint32_t src_level = 0;
        while (src_level < src_image.desc().levels && src_image.width(src_level) > dst_image.width(level))
          src_level++;
        if (src_level == src_image.desc().levels || src_image.width(src_level) != dst_image.width(level) ||
            src_image.height(src_level) != dst_image.height(level) ||
            src_image.depth(src_level) != dst_image.depth(level))
          return D3DERR_INVALIDCALL;
        uint32_t src_sub = src_image.subresource(face, src_level);
        uint32_t dst_sub = dst_image.subresource(face, level);
        uint8_t *data;
        uint32_t pitch, slice_pitch;
        HRESULT hr = src_image.cpuData(src_sub, data, pitch, slice_pitch);
        if (FAILED(hr))
          return hr;
        dst_image.uploadBox(dst_sub, dst_image.boxBounds(dst_sub), data, pitch, slice_pitch);
        dst_image.gpuWrote(dst_sub);
      }
    }
    dst->markMipsStale();
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetRenderTargetData(IDirect3DSurface9 *pRenderTarget, IDirect3DSurface9 *pDestSurface) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "GetRenderTargetData", 0, this, [&]() -> HRESULT {
    auto src = static_cast<MTLD3D9Surface *>(pRenderTarget);
    auto dst = static_cast<MTLD3D9Surface *>(pDestSurface);
    if (!src || !dst || !src->texture() || dst->texture() || dst->image()->desc().pool != D3DPOOL_SYSTEMMEM)
      return D3DERR_INVALIDCALL;
    if (src->width() != dst->width() || src->height() != dst->height() ||
        src->image()->desc().format != dst->image()->desc().format)
      return D3DERR_INVALIDCALL;

    RECT whole = src->image()->bounds(src->subresource());
    call_log_.copy("GetRenderTargetData", src, whole, dst, whole);
    return copyRect(src, whole, dst, {0, 0});
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetFrontBufferData(UINT iSwapChain, IDirect3DSurface9 *pDestSurface) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "GetFrontBufferData", 0, this, [&]() -> HRESULT {
    if (iSwapChain != 0 || !swapchain_)
      return D3DERR_INVALIDCALL;
    return swapchain_->GetFrontBufferData(pDestSurface);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::StretchRect(
    IDirect3DSurface9 *pSourceSurface, const RECT *pSourceRect, IDirect3DSurface9 *pDestSurface, const RECT *pDestRect,
    D3DTEXTUREFILTERTYPE Filter
) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "StretchRect", 0, this, [&]() -> HRESULT {
    auto src = static_cast<MTLD3D9Surface *>(pSourceSurface);
    auto dst = static_cast<MTLD3D9Surface *>(pDestSurface);
    if (!src || !dst || !src->texture() || !dst->texture() || src == dst)
      return D3DERR_INVALIDCALL;
    RECT src_rect = RectOrBounds(pSourceRect, *src);
    RECT dst_rect = RectOrBounds(pDestRect, *dst);
    if (!RectInside(src_rect, src->width(), src->height()) || !RectInside(dst_rect, dst->width(), dst->height()))
      return D3DERR_INVALIDCALL;
    if (src->image()->format().depth || dst->image()->format().depth) {
      D3D9_STUB_LOG("IDirect3DDevice9::StretchRect"); // depth StretchRect
      return D3DERR_INVALIDCALL;
    }

    call_log_.copy("StretchRect", src, src_rect, dst, dst_rect);
    uint32_t w = src_rect.right - src_rect.left, h = src_rect.bottom - src_rect.top;
    bool same_size = LONG(w) == dst_rect.right - dst_rect.left && LONG(h) == dst_rect.bottom - dst_rect.top;
    if (same_size && src->texture()->pixelFormat() == dst->texture()->pixelFormat())
      return copyRect(src, src_rect, dst, {dst_rect.left, dst_rect.top});
    HRESULT hr = renderer_->blit(src, src_rect, dst, dst_rect, Filter == D3DTEXF_LINEAR);
    if (FAILED(hr))
      return hr;
    dst->image()->gpuWrote(dst->subresource());
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ColorFill(IDirect3DSurface9 *pSurface, const RECT *pRect, D3DCOLOR color) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "ColorFill", 0, this, [&]() -> HRESULT {
    auto surface = static_cast<MTLD3D9Surface *>(pSurface);
    if (!surface || !surface->texture() || surface->image()->format().depth)
      return D3DERR_INVALIDCALL;
    RECT rect = RectOrBounds(pRect, *surface);
    if (!RectInside(rect, surface->width(), surface->height()))
      return D3DERR_INVALIDCALL;
    renderer_->fillRects(nullptr, {surface, nullptr}, {rect}, D3DCLEAR_TARGET, color, 0.0f, 0);
    surface->image()->gpuWrote(surface->subresource());
    return D3D_OK;
  });
}

HRESULT
MTLD3D9Device::fillDepth(MTLD3D9Surface *surface, const RECT &rect, float z) {
  if (!surface || !surface->texture() || !surface->image()->format().depth)
    return D3DERR_INVALIDCALL;
  if (!RectInside(rect, surface->width(), surface->height()))
    return D3DERR_INVALIDCALL;
  renderer_->fillRects(nullptr, {nullptr, surface}, {rect}, D3DCLEAR_ZBUFFER, 0, z, 0);
  surface->image()->gpuWrote(surface->subresource());
  return D3D_OK;
}

} // namespace dxmt

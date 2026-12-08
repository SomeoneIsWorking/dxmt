#include "d3d9_image.hpp"
#include "d3d9_device.hpp"
#include <algorithm>
#include <cstring>

namespace dxmt {

static uint32_t
FullChainLevels(uint32_t width, uint32_t height) {
  uint32_t levels = 1;
  while (width > 1 || height > 1) {
    width = std::max(width >> 1, 1u);
    height = std::max(height >> 1, 1u);
    levels++;
  }
  return levels;
}

bool
D3D9ClipRect(const D3D9Format &format, uint32_t width, uint32_t height, RECT &rect) {
  rect.left = std::max<LONG>(rect.left, 0);
  rect.top = std::max<LONG>(rect.top, 0);
  rect.right = std::min<LONG>(rect.right, LONG(width));
  rect.bottom = std::min<LONG>(rect.bottom, LONG(height));
  if (format.block) {
    rect.left &= ~3;
    rect.top &= ~3;
    rect.right = std::min<LONG>((rect.right + 3) & ~3, LONG((width + 3) & ~3u));
    rect.bottom = std::min<LONG>((rect.bottom + 3) & ~3, LONG((height + 3) & ~3u));
  }
  return rect.left < rect.right && rect.top < rect.bottom;
}

D3D9Image::D3D9Image(MTLD3D9Device *device, const Desc &desc, const D3D9Format &format) :
    device_(device),
    desc_(desc),
    format_(format) {}

HRESULT
D3D9Image::create(MTLD3D9Device *device, Desc desc, Rc<D3D9Image> &out) {
  D3D9Format format;
  if (!desc.width || !desc.height || !D3D9QueryFormat(device->mtlDevice(), desc.format, format))
    return D3DERR_INVALIDCALL;
  uint32_t max_levels = FullChainLevels(desc.width, desc.height);
  if (!desc.levels || desc.levels > max_levels)
    desc.levels = max_levels;
  if (desc.faces != 6)
    desc.faces = 1;

  Rc<D3D9Image> image = new D3D9Image(device, desc, format);
  image->subs_.resize(desc.faces * desc.levels);

  bool gpu = desc.pool != D3DPOOL_SYSTEMMEM && desc.pool != D3DPOOL_SCRATCH;
  if (gpu) {
    WMTTextureInfo info = {};
    info.pixel_format = format.pixel_format;
    info.width = desc.width;
    info.height = desc.height;
    info.depth = 1;
    info.array_length = 1;
    info.type = desc.faces == 6 ? WMTTextureTypeCube : WMTTextureType2D;
    info.mipmap_level_count = desc.levels;
    info.sample_count = 1;
    uint32_t usage = WMTTextureUsageShaderRead | WMTTextureUsagePixelFormatView;
    // ColorFill and StretchRect draw into default-pool images, so those can be rendered to.
    if (desc.usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL) || format.depth ||
        (desc.pool == D3DPOOL_DEFAULT && !format.block))
      usage |= WMTTextureUsageRenderTarget;
    info.usage = WMTTextureUsage(usage);
    info.options = WMTResourceStorageModePrivate;

    image->texture_ = new Texture(info, device->mtlDevice());
    Flags<TextureAllocationFlag> flags;
    flags.set(TextureAllocationFlag::GpuPrivate);
    auto allocation = image->texture_->allocate(flags);
    if (!allocation) {
      ERR("d3d9: failed to allocate a ", desc.width, "x", desc.height, " texture");
      return D3DERR_OUTOFVIDEOMEMORY;
    }
    auto _ = image->texture_->rename(std::move(allocation));
    for (uint32_t face = 0; face < desc.faces; face++) {
      for (uint32_t level = 0; level < desc.levels; level++) {
        auto &sub = image->subs_[image->subresource(face, level)];
        sub.view = image->texture_->createView(
            {.format = format.pixel_format,
             .type = WMTTextureType2D,
             .firstMiplevel = level,
             .miplevelCount = 1,
             .firstArraySlice = face,
             .arraySize = 1}
        );
        device->queue().initializer.initWithZero(
            image->texture_.ptr(), image->texture_->current(), face, level
        );
      }
    }
  }

  // System memory and managed images keep a CPU copy from the start, like D3D9 does; the
  // GPU copy starts zeroed, so the zeroed CPU copy matches it.
  if (!gpu || desc.pool == D3DPOOL_MANAGED) {
    for (uint32_t sub = 0; sub < image->subs_.size(); sub++) {
      image->allocateCpuCopy(image->subs_[sub], image->level(sub));
      image->subs_[sub].cpu_valid = true;
    }
  }
  out = std::move(image);
  return D3D_OK;
}

void
D3D9Image::allocateCpuCopy(Subresource &sub, uint32_t level) {
  if (!sub.data.empty())
    return;
  sub.pitch = (D3D9RowBytes(format_, width(level)) + 3) & ~3u;
  sub.data.resize(size_t(sub.pitch) * D3D9RowCount(format_, height(level)));
}

size_t
D3D9Image::byteOffset(const Subresource &sub, const RECT &rect) const {
  return size_t(D3D9RowCount(format_, rect.top)) * sub.pitch + D3D9RowBytes(format_, rect.left);
}

HRESULT
D3D9Image::readBack(uint32_t index) {
  auto &sub = subs_[index];
  bool same_layout = format_.upload == D3D9Upload::Copy || format_.upload == D3D9Upload::AlphaOne32 ||
                     format_.upload == D3D9Upload::AlphaOne1555 || format_.upload == D3D9Upload::AlphaOne4444;
  if (!same_layout || format_.depth) {
    ERR("d3d9: reading back a ", desc_.format, " image isn't handled");
    return D3DERR_INVALIDCALL;
  }
  uint32_t lvl = level(index);
  uint32_t w = width(lvl), h = height(lvl);
  if (format_.block) {
    w = (w + 3) & ~3u;
    h = (h + 3) & ~3u;
  }
  uint32_t row_bytes = D3D9MetalRowBytes(format_, w);
  uint32_t rows = D3D9RowCount(format_, h);
  return device_->stream().readTexture(
      texture_, lvl, face(index), 0, 0, w, h, row_bytes, rows,
      [&](const uint8_t *data, uint32_t bytes_per_row) {
        for (uint32_t y = 0; y < rows; y++)
          std::memcpy(sub.data.data() + size_t(y) * sub.pitch, data + size_t(y) * bytes_per_row, row_bytes);
      }
  );
}

HRESULT
D3D9Image::cpuData(uint32_t index, uint8_t *&data, uint32_t &pitch) {
  auto &sub = subs_[index];
  allocateCpuCopy(sub, level(index));
  if (!sub.cpu_valid) {
    HRESULT hr = readBack(index);
    if (FAILED(hr))
      return hr;
    sub.cpu_valid = true;
  }
  data = sub.data.data();
  pitch = sub.pitch;
  return D3D_OK;
}

HRESULT
D3D9Image::lock(uint32_t index, const RECT *rect, DWORD flags, D3DLOCKED_RECT &out) {
  out.pBits = nullptr;
  out.Pitch = 0;
  if (index >= subs_.size())
    return D3DERR_INVALIDCALL;
  auto &sub = subs_[index];
  if (sub.locked)
    return D3DERR_INVALIDCALL;
  uint32_t lvl = level(index);
  RECT r = rect ? *rect : bounds(index);
  if (!D3D9ClipRect(format_, width(lvl), height(lvl), r))
    r = {0, 0, 0, 0};

  allocateCpuCopy(sub, lvl);
  if (!sub.cpu_valid) {
    // A discarding lock overwrites everything it touches, so the GPU contents aren't needed.
    if (!(flags & D3DLOCK_DISCARD)) {
      HRESULT hr = readBack(index);
      if (FAILED(hr))
        return hr;
    }
    sub.cpu_valid = true;
  }

  out.pBits = sub.data.data() + byteOffset(sub, r);
  out.Pitch = sub.pitch;
  sub.locked = true;
  sub.lock_readonly = flags & D3DLOCK_READONLY;
  sub.lock_rect = r;
  return D3D_OK;
}

HRESULT
D3D9Image::unlock(uint32_t index) {
  if (index >= subs_.size() || !subs_[index].locked)
    return D3DERR_INVALIDCALL;
  auto &sub = subs_[index];
  sub.locked = false;
  if (!sub.lock_readonly && sub.lock_rect.right > sub.lock_rect.left)
    upload(index, sub.lock_rect);
  return D3D_OK;
}

void
D3D9Image::upload(uint32_t index, const RECT &rect) {
  auto &sub = subs_[index];
  RECT r = rect;
  uint32_t lvl = level(index);
  if (!D3D9ClipRect(format_, width(lvl), height(lvl), r))
    return;
  uploadRows(index, r, sub.data.data() + byteOffset(sub, r), sub.pitch);
}

void
D3D9Image::uploadRows(uint32_t index, const RECT &rect, const uint8_t *src, uint32_t src_pitch) {
  if (!texture_)
    return;
  uint32_t lvl = level(index);
  RECT r = rect;
  if (!D3D9ClipRect(format_, width(lvl), height(lvl), r))
    return;
  uint32_t w = r.right - r.left, h = r.bottom - r.top;
  uint32_t metal_row_bytes = D3D9MetalRowBytes(format_, w);
  uint32_t rows = D3D9RowCount(format_, h);

  std::vector<uint8_t> converted(size_t(metal_row_bytes) * rows);
  D3D9ConvertRows(format_, src, src_pitch, converted.data(), metal_row_bytes, w, rows, device_->palette());

  auto &stream = device_->stream();
  auto [staging, offset] = stream.stage(converted.data(), converted.size(), 16);
  stream.endPass();
  // Metal copies whole blocks, but a block-compressed level smaller than a block takes its
  // real size.
  uint32_t copy_w = std::min<uint32_t>(w, width(lvl) - r.left);
  uint32_t copy_h = std::min<uint32_t>(h, height(lvl) - r.top);
  stream.emit([texture = texture_, staging, offset, lvl, slice = face(index), x = uint32_t(r.left),
               y = uint32_t(r.top), copy_w, copy_h, metal_row_bytes, rows](ArgumentEncodingContext &ctx) {
    ctx.startBlitPass();
    auto dst = ctx.access(texture, lvl, slice, ResourceAccess::Write);
    auto &cmd = ctx.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_texture>();
    cmd.type = WMTBlitCommandCopyFromBufferToTexture;
    cmd.src = staging;
    cmd.src_offset = offset;
    cmd.bytes_per_row = metal_row_bytes;
    cmd.bytes_per_image = metal_row_bytes * rows;
    cmd.size = {copy_w, copy_h, 1};
    cmd.dst = dst;
    cmd.slice = slice;
    cmd.level = lvl;
    cmd.origin = {x, y, 0};
    ctx.endPass();
  });
}

} // namespace dxmt

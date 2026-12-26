#include "d3d9_image.hpp"
#include "d3d9_device.hpp"
#include <algorithm>
#include <cstring>

namespace dxmt {

static uint32_t
FullChainLevels(uint32_t width, uint32_t height, uint32_t depth) {
  uint32_t levels = 1;
  while (width > 1 || height > 1 || depth > 1) {
    width = std::max(width >> 1, 1u);
    height = std::max(height >> 1, 1u);
    depth = std::max(depth >> 1, 1u);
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

D3D9Image::~D3D9Image() {
  int64_t bytes = 0;
  for (auto &sub : subs_)
    bytes += int64_t(sub.data.size());
  device_->trace().cpuCopies(-bytes);
}

HRESULT
D3D9Image::create(MTLD3D9Device *device, Desc desc, Rc<D3D9Image> &out) {
  D3D9Format format;
  if (!desc.width || !desc.height || !D3D9QueryFormat(device->mtlDevice(), desc.format, format))
    return D3DERR_INVALIDCALL;
  if (!desc.volume)
    desc.depth = 1;
  if (!desc.depth || (desc.volume && format.depth))
    return D3DERR_INVALIDCALL;
  uint32_t max_levels = FullChainLevels(desc.width, desc.height, desc.depth);
  if (!desc.levels || desc.levels > max_levels)
    desc.levels = max_levels;
  if (desc.faces != 6 || desc.volume)
    desc.faces = 1;

  Rc<D3D9Image> image = new D3D9Image(device, desc, format);
  image->subs_.resize(desc.faces * desc.levels);

  bool gpu = desc.pool != D3DPOOL_SYSTEMMEM && desc.pool != D3DPOOL_SCRATCH;
  if (gpu) {
    WMTTextureInfo info = {};
    info.pixel_format = format.pixel_format;
    info.width = desc.width;
    info.height = desc.height;
    info.depth = desc.depth;
    info.array_length = 1;
    info.type = desc.volume ? WMTTextureType3D : desc.faces == 6 ? WMTTextureTypeCube : WMTTextureType2D;
    info.mipmap_level_count = desc.levels;
    info.sample_count = 1;
    uint32_t usage = WMTTextureUsageShaderRead | WMTTextureUsagePixelFormatView;
    // ColorFill and StretchRect draw into default-pool images, so those can be rendered to.
    if (!desc.volume && (desc.usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL) || format.depth ||
                         (desc.pool == D3DPOOL_DEFAULT && !format.block)))
      usage |= WMTTextureUsageRenderTarget;
    info.usage = WMTTextureUsage(usage);
    info.options = WMTResourceStorageModePrivate;

    D3D9Trace::Step step(device->trace(), "image", "allocate texture");
    image->texture_ = new Texture(info, device->mtlDevice());
    Flags<TextureAllocationFlag> flags;
    flags.set(TextureAllocationFlag::GpuPrivate);
    auto allocation = image->texture_->allocate(flags);
    if (!allocation) {
      ERR("d3d9: failed to allocate a ", desc.width, "x", desc.height, " texture");
      return D3DERR_OUTOFVIDEOMEMORY;
    }
    auto _ = image->texture_->rename(std::move(allocation));
    WMTPixelFormat srgb = D3D9SrgbPixelFormat(format.pixel_format);
    image->has_srgb_ = srgb != WMTPixelFormatInvalid;
    if (image->has_srgb_) {
      image->srgb_full_view_ = image->texture_->createView(
          {.format = srgb,
           .type = info.type,
           .firstMiplevel = 0,
           .miplevelCount = desc.levels,
           .firstArraySlice = 0,
           .arraySize = desc.faces}
      );
    }
    for (uint32_t face = 0; face < desc.faces; face++) {
      for (uint32_t level = 0; level < desc.levels; level++) {
        auto &sub = image->subs_[image->subresource(face, level)];
        if (!desc.volume) {
          TextureViewDescriptor view = {
              .format = format.pixel_format,
              .type = WMTTextureType2D,
              .firstMiplevel = level,
              .miplevelCount = 1,
              .firstArraySlice = face,
              .arraySize = 1
          };
          sub.view = image->texture_->createView(view);
          if (image->has_srgb_) {
            view.format = srgb;
            sub.srgb_view = image->texture_->createView(view);
          }
        }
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
  D3D9Trace::Step step(device_->trace(), "image", "allocate CPU copy");
  sub.pitch = (D3D9RowBytes(format_, width(level)) + 3) & ~3u;
  sub.slice_pitch = sub.pitch * D3D9RowCount(format_, height(level));
  sub.data.resize(size_t(sub.slice_pitch) * depth(level));
  device_->trace().cpuCopies(int64_t(sub.data.size()));
}

TextureViewKey
D3D9Image::sampleView(bool srgb) const {
  return srgb && has_srgb_ ? srgb_full_view_ : texture_->fullView;
}

bool
D3D9Image::clipBox(uint32_t sub, D3DBOX &box) const {
  uint32_t lvl = level(sub);
  RECT r = {LONG(box.Left), LONG(box.Top), LONG(box.Right), LONG(box.Bottom)};
  if (!D3D9ClipRect(format_, width(lvl), height(lvl), r))
    return false;
  box.Left = r.left;
  box.Top = r.top;
  box.Right = r.right;
  box.Bottom = r.bottom;
  box.Back = std::min(box.Back, depth(lvl));
  return box.Front < box.Back;
}

size_t
D3D9Image::byteOffset(uint32_t row_pitch, uint32_t slice_pitch, const D3DBOX &box) const {
  return size_t(box.Front) * slice_pitch + size_t(D3D9RowCount(format_, box.Top)) * row_pitch +
         D3D9RowBytes(format_, box.Left);
}

HRESULT
D3D9Image::readRect(uint32_t index, const RECT &rect, uint32_t z, uint8_t *dst, uint32_t dst_pitch) {
  bool same_layout = format_.upload == D3D9Upload::Copy || format_.upload == D3D9Upload::AlphaOne32 ||
                     format_.upload == D3D9Upload::AlphaOne1555 || format_.upload == D3D9Upload::AlphaOne4444;
  if (!same_layout || format_.depth) {
    ERR("d3d9: reading back a ", desc_.format, " image isn't handled");
    return D3DERR_INVALIDCALL;
  }
  uint32_t w = rect.right - rect.left, h = rect.bottom - rect.top;
  uint32_t row_bytes = D3D9MetalRowBytes(format_, w);
  uint32_t rows = D3D9RowCount(format_, h);
  return device_->stream().readTexture(
      texture_, level(index), face(index), rect.left, rect.top, z, w, h, row_bytes, rows,
      [&](const uint8_t *data, uint32_t bytes_per_row) {
        for (uint32_t y = 0; y < rows; y++)
          std::memcpy(dst + size_t(y) * dst_pitch, data + size_t(y) * bytes_per_row, row_bytes);
      }
  );
}

HRESULT
D3D9Image::readBack(uint32_t index) {
  auto &sub = subs_[index];
  uint32_t lvl = level(index);
  uint32_t w = width(lvl), h = height(lvl);
  if (format_.block) {
    w = (w + 3) & ~3u;
    h = (h + 3) & ~3u;
  }
  for (uint32_t z = 0; z < depth(lvl); z++) {
    HRESULT hr = readRect(index, {0, 0, LONG(w), LONG(h)}, z, sub.data.data() + size_t(z) * sub.slice_pitch, sub.pitch);
    if (FAILED(hr))
      return hr;
  }
  return D3D_OK;
}

HRESULT
D3D9Image::cpuData(uint32_t index, uint8_t *&data, uint32_t &pitch) {
  uint32_t slice_pitch;
  return cpuData(index, data, pitch, slice_pitch);
}

HRESULT
D3D9Image::cpuData(uint32_t index, uint8_t *&data, uint32_t &pitch, uint32_t &slice_pitch) {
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
  slice_pitch = sub.slice_pitch;
  return D3D_OK;
}

HRESULT
D3D9Image::lockRegion(uint32_t index, const D3DBOX &box, DWORD flags, uint8_t *&bits) {
  bits = nullptr;
  if (index >= subs_.size())
    return D3DERR_INVALIDCALL;
  auto &sub = subs_[index];
  if (sub.locked)
    return D3DERR_INVALIDCALL;
  allocateCpuCopy(sub, level(index));
  if (!sub.cpu_valid) {
    // A discarding lock overwrites everything it touches, so the GPU contents aren't needed.
    if (!(flags & D3DLOCK_DISCARD)) {
      HRESULT hr = readBack(index);
      if (FAILED(hr))
        return hr;
    }
    sub.cpu_valid = true;
  }
  bits = sub.data.data() + byteOffset(sub.pitch, sub.slice_pitch, box);
  sub.locked = true;
  sub.lock_readonly = flags & D3DLOCK_READONLY;
  held_.start();
  sub.lock_box = box;
  return D3D_OK;
}

HRESULT
D3D9Image::lock(uint32_t index, const RECT *rect, DWORD flags, D3DLOCKED_RECT &out) {
  out.pBits = nullptr;
  out.Pitch = 0;
  if (index >= subs_.size())
    return D3DERR_INVALIDCALL;
  D3DBOX box = boxBounds(index);
  if (rect) {
    box.Left = UINT(std::max<LONG>(rect->left, 0));
    box.Top = UINT(std::max<LONG>(rect->top, 0));
    box.Right = UINT(std::max<LONG>(rect->right, 0));
    box.Bottom = UINT(std::max<LONG>(rect->bottom, 0));
  }
  if (!clipBox(index, box))
    box = {0, 0, 0, 0, 0, 0};
  uint8_t *bits;
  HRESULT hr = lockRegion(index, box, flags, bits);
  if (FAILED(hr))
    return hr;
  out.pBits = bits;
  out.Pitch = INT(subs_[index].pitch);
  return D3D_OK;
}

HRESULT
D3D9Image::lockBox(uint32_t index, const D3DBOX *pbox, DWORD flags, D3DLOCKED_BOX &out) {
  out.pBits = nullptr;
  out.RowPitch = 0;
  out.SlicePitch = 0;
  if (index >= subs_.size())
    return D3DERR_INVALIDCALL;
  D3DBOX box = pbox ? *pbox : boxBounds(index);
  if (!clipBox(index, box))
    box = {0, 0, 0, 0, 0, 0};
  uint8_t *bits;
  HRESULT hr = lockRegion(index, box, flags, bits);
  if (FAILED(hr))
    return hr;
  out.pBits = bits;
  out.RowPitch = INT(subs_[index].pitch);
  out.SlicePitch = INT(subs_[index].slice_pitch);
  return D3D_OK;
}

HRESULT
D3D9Image::unlock(uint32_t index) {
  if (index >= subs_.size() || !subs_[index].locked)
    return D3DERR_INVALIDCALL;
  auto &sub = subs_[index];
  sub.locked = false;
  held_.end(device_->trace(), "image", "app writing into a lock");
  auto &b = sub.lock_box;
  if (!sub.lock_readonly && b.Right > b.Left && b.Back > b.Front) {
    auto rows = sub.data.data() + byteOffset(sub.pitch, sub.slice_pitch, b);
    device_->callLog().upload(*this, index, b, rows, sub.pitch);
    uploadBox(index, b, rows, sub.pitch, sub.slice_pitch);
  }
  return D3D_OK;
}

void
D3D9Image::upload(uint32_t index, const RECT &rect) {
  auto &sub = subs_[index];
  D3DBOX box = {UINT(rect.left), UINT(rect.top), UINT(rect.right), UINT(rect.bottom), 0, 1};
  if (!clipBox(index, box))
    return;
  uploadBox(index, box, sub.data.data() + byteOffset(sub.pitch, sub.slice_pitch, box), sub.pitch, sub.slice_pitch);
}

void
D3D9Image::uploadRows(uint32_t index, const RECT &rect, const uint8_t *src, uint32_t src_pitch) {
  D3DBOX box = {UINT(rect.left), UINT(rect.top), UINT(rect.right), UINT(rect.bottom), 0, 1};
  uploadBox(index, box, src, src_pitch, 0);
}

void
D3D9Image::uploadBox(
    uint32_t index, const D3DBOX &box, const uint8_t *src, uint32_t row_pitch, uint32_t slice_pitch
) {
  if (!texture_)
    return;
  uint32_t lvl = level(index);
  D3DBOX b = box;
  if (!clipBox(index, b))
    return;
  // Clipping may round the box's corner to a block: the source moves with it.
  src += byteOffset(row_pitch, slice_pitch, b) - byteOffset(row_pitch, slice_pitch, box);
  uint32_t w = b.Right - b.Left, h = b.Bottom - b.Top, d = b.Back - b.Front;
  uint32_t metal_row_bytes = D3D9MetalRowBytes(format_, w);
  uint32_t rows = D3D9RowCount(format_, h);
  uint32_t metal_image_bytes = metal_row_bytes * rows;

  std::vector<uint8_t> converted(size_t(metal_image_bytes) * d);
  for (uint32_t z = 0; z < d; z++) {
    D3D9ConvertRows(
        format_, src + size_t(z) * slice_pitch, row_pitch, converted.data() + size_t(z) * metal_image_bytes,
        metal_row_bytes, w, rows, device_->palette()
    );
  }

  auto &stream = device_->stream();
  auto [staging, offset] = stream.stage(converted.data(), converted.size(), 16);
  stream.endPass();
  // Metal copies whole blocks, but a block-compressed level smaller than a block takes its
  // real size.
  uint32_t copy_w = std::min<uint32_t>(w, width(lvl) - b.Left);
  uint32_t copy_h = std::min<uint32_t>(h, height(lvl) - b.Top);
  stream.emit([texture = texture_, staging, offset, lvl, slice = face(index), x = b.Left, y = b.Top, z = b.Front,
               copy_w, copy_h, d, metal_row_bytes, metal_image_bytes](ArgumentEncodingContext &ctx) {
    ctx.startBlitPass();
    auto dst = ctx.access(texture, lvl, slice, ResourceAccess::Write);
    auto &cmd = ctx.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_texture>();
    cmd.type = WMTBlitCommandCopyFromBufferToTexture;
    cmd.src = staging;
    cmd.src_offset = offset;
    cmd.bytes_per_row = metal_row_bytes;
    cmd.bytes_per_image = metal_image_bytes;
    cmd.size = {copy_w, copy_h, d};
    cmd.dst = dst;
    cmd.slice = slice;
    cmd.level = lvl;
    cmd.origin = {x, y, z};
    ctx.endPass();
  });
}

} // namespace dxmt

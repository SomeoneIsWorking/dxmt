#pragma once

#include "d3d9_format.hpp"
#include "d3d9_trace.hpp"
#include "dxmt_texture.hpp"
#include "rc/util_rc.hpp"
#include "rc/util_rc_ptr.hpp"
#include <vector>

namespace dxmt {

class MTLD3D9Device;

// The pixels behind a d3d9 texture or surface: a Metal texture (none in system memory) and,
// once something locks it, a CPU copy of each subresource in the D3D9 layout. Lock hands out
// the CPU copy; Unlock uploads the locked rectangle in command order, so draws recorded before
// the lock still see the old contents.
class D3D9Image : public RcObject {
public:
  struct Desc {
    D3DFORMAT format;
    D3DPOOL pool;
    DWORD usage;
    uint32_t width;
    uint32_t height;
    uint32_t levels; // 0: the full chain
    uint32_t faces;  // 1, or 6 for a cube
    uint32_t depth = 1;
    bool volume = false;
  };

  static HRESULT create(MTLD3D9Device *device, Desc desc, Rc<D3D9Image> &out);
  ~D3D9Image();

  const Desc &
  desc() const {
    return desc_;
  }

  const D3D9Format &
  format() const {
    return format_;
  }

  // null in system memory
  const Rc<Texture> &
  texture() const {
    return texture_;
  }

  uint32_t
  subresourceCount() const {
    return uint32_t(subs_.size());
  }

  uint32_t
  subresource(uint32_t face, uint32_t level) const {
    return face * desc_.levels + level;
  }

  uint32_t
  level(uint32_t sub) const {
    return sub % desc_.levels;
  }

  uint32_t
  face(uint32_t sub) const {
    return sub / desc_.levels;
  }

  uint32_t
  width(uint32_t level) const {
    return std::max(desc_.width >> level, 1u);
  }

  uint32_t
  height(uint32_t level) const {
    return std::max(desc_.height >> level, 1u);
  }

  uint32_t
  depth(uint32_t level) const {
    return std::max(desc_.depth >> level, 1u);
  }

  // A 2D view of one level of one face (none for a volume): render targets and copies use it;
  // `srgb` gives the sRGB view where the format has one.
  TextureViewKey
  view(uint32_t sub, bool srgb = false) const {
    return srgb && has_srgb_ ? subs_[sub].srgb_view : subs_[sub].view;
  }

  // The view a shader samples: every level and face, sRGB-decoded when asked and possible.
  TextureViewKey sampleView(bool srgb) const;

  // The format reads and writes through an sRGB view.
  bool
  hasSrgb() const {
    return has_srgb_;
  }

  HRESULT lock(uint32_t sub, const RECT *rect, DWORD flags, D3DLOCKED_RECT &out);
  HRESULT lockBox(uint32_t sub, const D3DBOX *box, DWORD flags, D3DLOCKED_BOX &out);
  HRESULT unlock(uint32_t sub);

  bool
  locked(uint32_t sub) const {
    return subs_[sub].locked;
  }

  // The CPU copy of a subresource, brought up to date with the GPU first.
  HRESULT cpuData(uint32_t sub, uint8_t *&data, uint32_t &pitch);
  // The same with the bytes between a volume's slices.
  HRESULT cpuData(uint32_t sub, uint8_t *&data, uint32_t &pitch, uint32_t &slice_pitch);

  // Reads a rectangle of slice `z` of a subresource from the Metal texture into CPU memory in the
  // D3D9 layout, waiting for the GPU. Only formats stored as D3D9 lays them out can be read.
  HRESULT readRect(uint32_t sub, const RECT &rect, uint32_t z, uint8_t *dst, uint32_t dst_pitch);

  // The CPU copy of a subresource holds what the GPU has, so reading it needs no GPU work.
  bool
  cpuValid(uint32_t sub) const {
    return subs_[sub].cpu_valid;
  }

  // Uploads a rectangle of the CPU copy into the Metal texture.
  void upload(uint32_t sub, const RECT &rect);

  // Uploads rows in this image's D3D9 layout into a rectangle of the Metal texture; `src`
  // points at the rectangle's first row.
  void uploadRows(uint32_t sub, const RECT &rect, const uint8_t *src, uint32_t src_pitch);

  // The same for a box of a volume; `src` points at the box's first row of its first slice.
  void uploadBox(uint32_t sub, const D3DBOX &box, const uint8_t *src, uint32_t row_pitch, uint32_t slice_pitch);

  // Records that the GPU wrote the subresource, so the CPU copy is stale.
  void
  gpuWrote(uint32_t sub) {
    subs_[sub].cpu_valid = false;
  }

  // The full rectangle of a subresource.
  RECT
  bounds(uint32_t sub) const {
    return {0, 0, LONG(width(level(sub))), LONG(height(level(sub)))};
  }

  // The full box of a subresource.
  D3DBOX
  boxBounds(uint32_t sub) const {
    uint32_t lvl = level(sub);
    return {0, 0, width(lvl), height(lvl), 0, depth(lvl)};
  }

private:
  struct Subresource {
    std::vector<uint8_t> data;
    uint32_t pitch = 0;
    uint32_t slice_pitch = 0;
    bool cpu_valid = false;
    bool locked = false;
    bool lock_readonly = false;
    D3DBOX lock_box = {};
    TextureViewKey view;
    TextureViewKey srgb_view;
  };

  D3D9Image(MTLD3D9Device *device, const Desc &desc, const D3D9Format &format);
  void allocateCpuCopy(Subresource &sub, uint32_t level);
  HRESULT readBack(uint32_t sub);
  // Clips a box to a subresource and aligns it to the format's blocks; false if empty.
  bool clipBox(uint32_t sub, D3DBOX &box) const;
  // Where a box starts in a CPU copy; block formats round to blocks.
  size_t byteOffset(uint32_t row_pitch, uint32_t slice_pitch, const D3DBOX &box) const;
  // Locks a clipped box (empty for nothing) and returns its first byte.
  HRESULT lockRegion(uint32_t sub, const D3DBOX &box, DWORD flags, uint8_t *&bits);

  MTLD3D9Device *device_;
  Desc desc_;
  D3D9Format format_;
  Rc<Texture> texture_;
  bool has_srgb_ = false;
  TextureViewKey srgb_full_view_;
  std::vector<Subresource> subs_;
  D3D9Trace::Span held_;
};

// Clamps a rectangle to a subresource and aligns it to the format's blocks; false if empty.
bool D3D9ClipRect(const D3D9Format &format, uint32_t width, uint32_t height, RECT &rect);

} // namespace dxmt

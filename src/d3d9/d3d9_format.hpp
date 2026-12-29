#pragma once
#include "Metal.hpp"
#include "d3d9.h"
#include <cstdint>

namespace dxmt {

// How a D3D9 format's bytes become the Metal texture's bytes on upload.
enum class D3D9Upload : uint8_t {
  Copy,
  AlphaOne32,   // X8R8G8B8, X8B8G8R8: alpha byte set to 0xff
  AlphaOne1555, // X1R5G5B5
  AlphaOne4444, // X4R4G4B4
  L8,           // to BGRA8
  A8L8,         // to BGRA8
  A4L4,         // to BGRA8
  P8,           // to BGRA8 through the current palette
};

struct D3D9Format {
  D3DFORMAT format;
  WMTPixelFormat pixel_format;
  // bytes per texel, or per 4x4 block when `block`, in the D3D9 layout the application sees
  uint32_t bytes_per_element;
  // the same in the Metal texture
  uint32_t metal_bytes_per_element;
  bool block;
  bool depth;
  bool stencil;
  D3D9Upload upload;
};

// Fills `out` for a format this front end can create textures and surfaces in.
bool D3D9QueryFormat(WMT::Device device, D3DFORMAT format, D3D9Format &out);

// The sRGB form of a pixel format, or WMTPixelFormatInvalid when it has none.
WMTPixelFormat D3D9SrgbPixelFormat(WMTPixelFormat format);

// Bytes per row and rows of a width x height region in the D3D9 layout.
uint32_t D3D9RowBytes(const D3D9Format &format, uint32_t width);
uint32_t D3D9RowCount(const D3D9Format &format, uint32_t height);
// Bytes per row of the same region in the Metal layout.
uint32_t D3D9MetalRowBytes(const D3D9Format &format, uint32_t width);

// Converts `rows` rows of `width` texels from the D3D9 layout to the Metal layout.
// `palette` (256 entries) is used by P8 only.
void D3D9ConvertRows(
    const D3D9Format &format, const uint8_t *src, uint32_t src_pitch, uint8_t *dst, uint32_t dst_pitch,
    uint32_t width, uint32_t rows, const PALETTEENTRY *palette
);

// Whether texels in the Metal layout can be turned back: not depth, nor P8, whose palette may
// have changed since.
bool D3D9CanReadBack(const D3D9Format &format);
// The way back of D3D9ConvertRows, for a format D3D9CanReadBack accepts.
void D3D9ConvertRowsBack(
    const D3D9Format &format, const uint8_t *src, uint32_t src_pitch, uint8_t *dst, uint32_t dst_pitch,
    uint32_t width, uint32_t rows
);

} // namespace dxmt

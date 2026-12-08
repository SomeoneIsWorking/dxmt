#pragma once

#include "d3d9.h"
#include <cstdint>
#include <string>
#include <string_view>

namespace dxmt {

// Where a vertex input comes from: D3DDECLTYPE_UNUSED when the layout doesn't have it.
struct D3D9VertexInput {
  uint8_t stream;
  uint8_t type;
  uint16_t offset;
};

// The Metal source both generators start with: metal_stdlib, `fetch_<type>(device const uchar *)`
// for each D3DDECLTYPE, `d3d9_fog_factor(mode, distance, params)` (D3DFOG_*; start, end, density),
// `d3d9_pixel_center(clip, viewport)` (moves a clip position to D3D9's pixel centres) and
// `d3d9_compare(func, a, b)` (D3DCMP_*).
std::string_view D3D9MSLPrelude();

// The fetch of `input` for vertex `vid` from buffer `stream<n>`, the stride read from
// `<strides>[n]`; `fallback` when the layout doesn't have the input.
std::string D3D9VertexFetch(const D3D9VertexInput &input, const char *strides, const char *fallback);

} // namespace dxmt

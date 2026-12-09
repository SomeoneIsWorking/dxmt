#pragma once

#include "d3d9_pipelines.hpp"
#include "d3d9_state.hpp"
#include "d3d9_surface.hpp"
#include <vector>

namespace dxmt {

class MTLD3D9Device;

// One Draw* call.
struct D3D9DrawCall {
  D3DPRIMITIVETYPE type;
  UINT primitive_count;
  UINT start_vertex; // non-indexed draws
  bool indexed;
  INT base_vertex;
  UINT start_index;
  // DrawPrimitiveUP and DrawIndexedPrimitiveUP data, null for buffer draws
  const void *up_vertices;
  UINT up_stride;
  UINT up_vertex_count; // vertices to copy from up_vertices
  const void *up_indices;
  D3DFORMAT up_index_format;
};

// The render targets a draw writes.
struct D3D9DrawTargets {
  MTLD3D9Surface *color; // null only for a depth fill
  MTLD3D9Surface *depth; // may be null
};

// Turns device state into Metal work: fixed-function draws, rectangle fills and scaled copies.
class D3D9Renderer {
public:
  explicit D3D9Renderer(MTLD3D9Device *device);

  HRESULT draw(const D3D9State &state, const D3D9DrawTargets &targets, const D3D9DrawCall &call);

  // Fills rectangles (pixels, already clipped to the targets) on the color target, the depth
  // target or both, like Clear (with the device state, for sRGB writes) and ColorFill (null).
  void fillRects(
      const D3D9State *state, const D3D9DrawTargets &targets, const std::vector<RECT> &rects, DWORD flags,
      D3DCOLOR color, float z, DWORD stencil
  );

  // Draws src_rect of `src` scaled into dst_rect of `dst`.
  HRESULT blit(MTLD3D9Surface *src, const RECT &src_rect, MTLD3D9Surface *dst, const RECT &dst_rect, bool linear);

  // Starts the render pass for `targets`.
  // Draws write the color target through its sRGB view when D3DRS_SRGBWRITEENABLE asks and the
  // format has one.
  bool srgbWrite(const D3D9State *state, const D3D9DrawTargets &targets) const;
  void beginPass(const D3D9DrawTargets &targets, bool srgb_write);

private:
  bool buildKey(
      const D3D9State &state, const MTLD3D9VertexDeclaration &decl, const D3D9DrawCall &call, D3D9FFKey &key
  ) const;
  void fillConstants(const D3D9State &state, D3D9FFConstants &c) const;
  D3D9VSKey vertexShaderKey(
      const D3D9State &state, const MTLD3D9VertexDeclaration &decl, const D3D9FFKey &ff,
      const MTLD3D9VertexShader &vs
  ) const;
  D3D9PSKey pixelShaderKey(const D3D9State &state, const D3D9ShaderSemantics &linked) const;
  // Each stage's constants, staged for this draw: the shader's when one is bound, else `ff`.
  std::pair<WMT::Buffer, uint64_t> stageVertexConstants(const D3D9State &state, const D3D9FFConstants &ff, bool shader);
  std::pair<WMT::Buffer, uint64_t>
  stageFragmentConstants(const D3D9State &state, const D3D9FFConstants &ff, bool shader);
  D3D9OutputKey
  outputKey(const D3D9State *state, const D3D9DrawTargets &targets, bool write_color, bool srgb_write) const;

  MTLD3D9Device *device_;
  D3D9PipelineCache pipelines_;
};

// The color channels a format stores no alpha for.
bool D3D9FormatHasNoAlpha(D3DFORMAT format);

} // namespace dxmt

// Milestone 1 stand-in for the fixed-function emulator: draws pre-transformed
// (D3DFVF_XYZRHW | D3DFVF_DIFFUSE) vertices. See d3d9_fixed_function.hpp.

#include <metal_stdlib>
using namespace metal;

struct pretransformed_params {
  float render_target_width;
  float render_target_height;
  uint stride;
  uint padding;
};

struct pretransformed_out {
  float4 position [[position]];
  float4 color;
};

[[vertex]] pretransformed_out
d3d9_ff_pretransformed_vs(
    uint vid [[vertex_id]], device const uchar *vertices [[buffer(30)]],
    device const pretransformed_params &params [[buffer(29)]]
) {
  device const uchar *v = vertices + vid * params.stride;
  device const float *xyzrhw = (device const float *)v;
  uint diffuse = *(device const uint *)(v + 16);

  float rhw = xyzrhw[3];
  float w = (rhw == 0.0f || isinf(rhw)) ? 1.0f : 1.0f / rhw;

  // D3D9 puts pixel centers on integer screen coordinates, Metal on half
  // integers, so a D3D9 coordinate is half a pixel up and left of Metal's.
  float2 screen = float2(xyzrhw[0], xyzrhw[1]) + 0.5f;
  float2 ndc = float2(
      screen.x / params.render_target_width * 2.0f - 1.0f, 1.0f - screen.y / params.render_target_height * 2.0f
  );

  pretransformed_out out;
  out.position = float4(ndc * w, xyzrhw[2] * w, w);
  // D3DCOLOR is 0xAARRGGBB, so in memory B, G, R, A.
  float4 bgra = unpack_unorm4x8_to_float(diffuse);
  out.color = bgra.zyxw;
  return out;
}

[[fragment]] float4
d3d9_ff_pretransformed_ps(pretransformed_out in [[stage_in]]) {
  return in.color;
}

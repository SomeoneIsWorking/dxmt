#include "d3d9_msl_prelude.hpp"

namespace dxmt {

namespace {

constexpr std::string_view kPrelude = R"(#include <metal_stdlib>
using namespace metal;

static float4 fetch_float1(device const uchar *p) { return float4(*(device const float *)p, 0, 0, 1); }
static float4 fetch_float2(device const uchar *p) { return float4(*(device const packed_float2 *)p, 0, 1); }
static float4 fetch_float3(device const uchar *p) { return float4(*(device const packed_float3 *)p, 1); }
static float4 fetch_float4(device const uchar *p) { return float4(*(device const packed_float4 *)p); }
static float4 fetch_d3dcolor(device const uchar *p) { return unpack_unorm4x8_to_float(*(device const uint *)p).zyxw; }
static float4 fetch_ubyte4(device const uchar *p) { return float4(*(device const uchar4 *)p); }
static float4 fetch_ubyte4n(device const uchar *p) { return unpack_unorm4x8_to_float(*(device const uint *)p); }
static float4 fetch_short2(device const uchar *p) { return float4(float2(*(device const short2 *)p), 0, 1); }
static float4 fetch_short4(device const uchar *p) { return float4(*(device const short4 *)p); }
static float4 fetch_short2n(device const uchar *p) { return float4(max(float2(*(device const short2 *)p) / 32767.0, -1.0), 0, 1); }
static float4 fetch_short4n(device const uchar *p) { return max(float4(*(device const short4 *)p) / 32767.0, -1.0); }
static float4 fetch_ushort2n(device const uchar *p) { return float4(float2(*(device const ushort2 *)p) / 65535.0, 0, 1); }
static float4 fetch_ushort4n(device const uchar *p) { return float4(*(device const ushort4 *)p) / 65535.0; }
static float4 fetch_udec3(device const uchar *p) {
  uint v = *(device const uint *)p;
  return float4(v & 1023, (v >> 10) & 1023, (v >> 20) & 1023, 1);
}
static float4 fetch_dec3n(device const uchar *p) {
  int v = *(device const int *)p;
  int3 c = int3(v << 22, v << 12, v << 2) >> 22;
  return float4(max(float3(c) / 511.0, -1.0), 1);
}
static float4 fetch_float16_2(device const uchar *p) { return float4(float2(*(device const half2 *)p), 0, 1); }
static float4 fetch_float16_4(device const uchar *p) { return float4(*(device const half4 *)p); }

static float d3d9_fog_factor(uint mode, float d, float4 params) {
  if (mode == 3)
    return saturate((params.y - d) / (params.y - params.x));
  if (mode == 1)
    return saturate(exp(-d * params.z));
  float e = d * params.z;
  return saturate(exp(-e * e));
}

// D3D9 pixel centres sit on integer coordinates, Metal's on half-integers.
static float4 d3d9_pixel_center(float4 clip, float4 viewport) {
  clip.xy += float2(1.0 / viewport.z, -1.0 / viewport.w) * clip.w;
  return clip;
}

static bool d3d9_compare(uint func, float a, float b) {
  switch (func) {
  case 1: return false;
  case 2: return a < b;
  case 3: return a == b;
  case 4: return a <= b;
  case 5: return a > b;
  case 6: return a != b;
  case 7: return a >= b;
  default: return true;
  }
}
)";

const char *
FetchFunction(uint8_t type) {
  switch (type) {
  case D3DDECLTYPE_FLOAT1:
    return "fetch_float1";
  case D3DDECLTYPE_FLOAT2:
    return "fetch_float2";
  case D3DDECLTYPE_FLOAT3:
    return "fetch_float3";
  case D3DDECLTYPE_FLOAT4:
    return "fetch_float4";
  case D3DDECLTYPE_D3DCOLOR:
    return "fetch_d3dcolor";
  case D3DDECLTYPE_UBYTE4:
    return "fetch_ubyte4";
  case D3DDECLTYPE_UBYTE4N:
    return "fetch_ubyte4n";
  case D3DDECLTYPE_SHORT2:
    return "fetch_short2";
  case D3DDECLTYPE_SHORT4:
    return "fetch_short4";
  case D3DDECLTYPE_SHORT2N:
    return "fetch_short2n";
  case D3DDECLTYPE_SHORT4N:
    return "fetch_short4n";
  case D3DDECLTYPE_USHORT2N:
    return "fetch_ushort2n";
  case D3DDECLTYPE_USHORT4N:
    return "fetch_ushort4n";
  case D3DDECLTYPE_UDEC3:
    return "fetch_udec3";
  case D3DDECLTYPE_DEC3N:
    return "fetch_dec3n";
  case D3DDECLTYPE_FLOAT16_2:
    return "fetch_float16_2";
  case D3DDECLTYPE_FLOAT16_4:
    return "fetch_float16_4";
  default:
    return nullptr;
  }
}

} // namespace

std::string_view
D3D9MSLPrelude() {
  return kPrelude;
}

std::string
D3D9VertexFetch(const D3D9VertexInput &input, const char *strides, const char *fallback) {
  auto fn = FetchFunction(input.type);
  if (!fn)
    return fallback;
  auto stream = std::to_string(input.stream);
  return std::string(fn) + "(stream" + stream + " + vid * " + strides + "[" + stream + "] + " +
         std::to_string(input.offset) + ")";
}

} // namespace dxmt

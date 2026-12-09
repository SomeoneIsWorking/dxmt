#pragma once

#include "d3d9_msl_prelude.hpp"
#include "d3d9_sampler_key.hpp"
#include "d3d9_shader_bytecode.hpp"
#include <string>
#include <type_traits>
#include <vector>

namespace dxmt {

/*
 * SM1-3 shaders as generated Metal source. A shader's Metal function depends on the shader and a
 * variant key (the state that changes its code); its constants come in a per-draw buffer.
 */

inline constexpr uint32_t kD3D9VSFloatConstants = 256;
inline constexpr uint32_t kD3D9PSFloatConstants = 224;
inline constexpr uint32_t kD3D9ShaderIntConstants = 16;
inline constexpr uint32_t kD3D9ShaderBoolConstants = 16;
inline constexpr uint32_t kD3D9PSSamplers = 16;
inline constexpr uint32_t kD3D9VSSamplers = 4; // D3DVERTEXTEXTURESAMPLER0-3
inline constexpr uint32_t kD3D9ShaderClipPlanes = 6;

// Stage values link by D3DDECLUSAGE * 16 + usage index.
struct D3D9ShaderSemantics {
  uint64_t bits[4];

  void
  set(uint32_t usage, uint32_t index) {
    uint32_t id = usage * 16 + index;
    bits[id >> 6] |= 1ull << (id & 63);
  }
  bool
  has(uint32_t usage, uint32_t index) const {
    uint32_t id = usage * 16 + index;
    return (bits[id >> 6] >> (id & 63)) & 1;
  }
};

struct D3D9VSConstants {
  float f[kD3D9VSFloatConstants][4];
  int32_t i[kD3D9ShaderIntConstants][4];
  uint32_t b[kD3D9ShaderBoolConstants];
  float viewport[4]; // x, y, width, height
  float clip_planes[kD3D9ShaderClipPlanes][4];
  float point_size[4]; // size, min, max
  uint32_t strides[16];
};

struct D3D9PSConstants {
  float f[kD3D9PSFloatConstants][4];
  int32_t i[kD3D9ShaderIntConstants][4];
  uint32_t b[kD3D9ShaderBoolConstants];
  float bump_env[8][4];       // D3DTSS_BUMPENVMAT00, 01, 10, 11
  float bump_luminance[8][4]; // D3DTSS_BUMPENVLSCALE, LOFFSET
  float lod_bias[kD3D9PSSamplers][4];
  float alpha_ref[4]; // 0-255
  float fog_color[4];
  float fog_params[4]; // start, end, density
};

// Compared and hashed as bytes, so always built from a zeroed value.
struct D3D9VSKey {
  D3D9VertexInput inputs[16]; // by input register
  uint8_t points;
  uint8_t clip_planes; // enabled planes, bit per plane
  uint8_t fog_table;   // the fog output carries the depth, for table fog
  uint8_t padding;
  D3D9SamplerKey samplers[kD3D9VSSamplers];
};
static_assert(std::has_unique_object_representations_v<D3D9VSKey>);

struct D3D9PSKey {
  D3D9SamplerKey samplers[kD3D9PSSamplers];
  uint8_t projected[8]; // ps 1.0-1.3: the coordinate component tex divides by, 0 for none
  uint8_t alpha_func;   // D3DCMPFUNC, 0 when the alpha test is off
  uint8_t fog_enable;
  uint8_t fog_table_mode;
  uint8_t flat;
  uint8_t padding[4];
  D3D9ShaderSemantics linked; // what the vertex stage writes
};
static_assert(std::has_unique_object_representations_v<D3D9PSKey>);

struct D3D9ShaderInput {
  uint8_t reg;
  uint8_t usage;
  uint8_t index;
};

// The input registers a vertex shader declares.
std::vector<D3D9ShaderInput> D3D9VertexShaderInputs(const D3D9ShaderProgram &vs);

// What a vertex shader's stage writes: always colours 0-1, fog and texture coordinates 0-7, for
// the fixed-function pixel stage.
D3D9ShaderSemantics D3D9VertexShaderOutputs(const D3D9ShaderProgram &vs);

// Metal source with `d3d9_vs` or `d3d9_ps`; empty, with a warning logged, for a shader it can't
// translate.
std::string D3D9VertexShaderMSL(const D3D9ShaderProgram &vs, const D3D9VSKey &key);
std::string D3D9PixelShaderMSL(const D3D9ShaderProgram &ps, const D3D9PSKey &key);

} // namespace dxmt

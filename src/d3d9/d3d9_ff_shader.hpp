#pragma once

#include "d3d9.h"
#include "d3d9_sampler_key.hpp"
#include "d3d9_shader_msl.hpp"
#include "d3d9_msl_prelude.hpp"
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>

namespace dxmt {

/*
 * The fixed-function pipeline as generated Metal source. The device turns its state into a
 * D3D9FFKey (everything that changes the code) and a D3D9FFConstants block (everything that
 * only changes values); D3D9GenerateFFShader writes one vertex and one fragment function for
 * a key.
 */

inline constexpr uint32_t kD3D9FFStageCount = 8;
inline constexpr uint32_t kD3D9FFLightCount = 8;
inline constexpr uint32_t kD3D9FFClipPlaneCount = 6;
// Vertex streams take buffer slots 0-15; the constants sit after them in both stages.
inline constexpr uint8_t kD3D9FFConstantsSlot = 16;

struct D3D9FFStage {
  uint8_t color_op;
  uint8_t color_arg[3]; // D3DTSS_COLORARG0, 1, 2
  uint8_t alpha_op;
  uint8_t alpha_arg[3];
  uint8_t result_temp; // D3DTSS_RESULTARG is D3DTA_TEMP
  D3D9SamplerKey sampler; // texture None when the stage doesn't sample
};

// Texture coordinate n of the vertex stage, for the fixed-function stage n or a pixel shader's.
struct D3D9FFCoord {
  uint8_t written;
  uint8_t index;           // the vertex's set, from D3DTSS_TEXCOORDINDEX
  uint8_t gen;             // D3DTSS_TCI_* >> 16
  uint8_t transform_flags; // D3DTSS_TEXTURETRANSFORMFLAGS
  uint8_t components;      // of the vertex's set, 1-4
};

// Compared and hashed as bytes, so it is always built from a zeroed value.
struct D3D9FFKey {
  D3D9VertexInput position;
  D3D9VertexInput normal;
  D3D9VertexInput color[2];
  D3D9VertexInput psize;
  D3D9VertexInput texcoord[8];
  uint8_t pretransformed;
  uint8_t lighting;
  uint8_t normalize_normals;
  uint8_t local_viewer;
  uint8_t color_vertex;
  uint8_t specular_enable;
  uint8_t diffuse_source;
  uint8_t ambient_source;
  uint8_t specular_source;
  uint8_t emissive_source;
  uint8_t light_count;
  uint8_t light_types[kD3D9FFLightCount];
  uint8_t fog_enable;
  uint8_t fog_table_mode;
  uint8_t fog_vertex_mode;
  uint8_t range_fog;
  uint8_t flat_shading;
  uint8_t points;
  uint8_t clip_planes;
  uint8_t alpha_func; // D3DCMPFUNC, 0 when the alpha test is off
  uint8_t stage_count;
  D3D9FFStage stages[kD3D9FFStageCount];
  D3D9FFCoord coords[kD3D9FFStageCount];

  bool
  operator==(const D3D9FFKey &other) const {
    return std::memcmp(this, &other, sizeof(*this)) == 0;
  }
};

// No padding bytes, so comparing and hashing the bytes is exact.
static_assert(std::has_unique_object_representations_v<D3D9FFKey>);

struct D3D9FFKeyHash {
  size_t operator()(const D3D9FFKey &key) const;
};

struct D3D9FFLightConstants {
  float diffuse[4];
  float specular[4];
  float ambient[4];
  float position[4];  // view space
  float direction[4]; // view space, towards where the light shines
  float range_falloff_att0_att1[4];
  float att2_cos_theta_cos_phi[4]; // cosines of half the spot angles
};

// Matrices are D3D row-major: Metal reads each as the transpose, so `m * v` in the shader is
// D3D's `v * M`.
struct D3D9FFConstants {
  float world[16];
  float world_view[16];
  float projection[16];
  float normal[16]; // inverse transpose of world_view
  float texture[8][16];
  float viewport[4];    // x, y, width, height
  float depth_range[4]; // min z, max z
  float material_diffuse[4];
  float material_ambient[4];
  float material_specular[4];
  float material_emissive[4];
  float material_power[4];
  float ambient[4];
  D3D9FFLightConstants lights[kD3D9FFLightCount];
  float fog_color[4];
  float fog_params[4]; // start, end, density
  float texture_factor[4];
  float stage_constants[kD3D9FFStageCount][4];
  float alpha_ref[4]; // 0-255
  float clip_planes[kD3D9FFClipPlaneCount][4];
  float point_size[4]; // size, min, max
  float lod_bias[kD3D9FFStageCount][4];
  uint32_t strides[16];
};

// What the fixed-function vertex stage writes for a key: colours 0-1, fog and the texture
// coordinates of the stages that sample.
D3D9ShaderSemantics D3D9FFVertexOutputs(const D3D9FFKey &key);

// Metal source with `d3d9_ff_vs` and `d3d9_ff_ps`.
std::string D3D9GenerateFFShader(const D3D9FFKey &key);

} // namespace dxmt

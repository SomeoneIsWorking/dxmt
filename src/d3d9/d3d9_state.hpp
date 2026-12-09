#pragma once

#include "com/com_pointer.hpp"
#include "d3d9_buffer.hpp"
#include "d3d9_shader.hpp"
#include "d3d9_shader_msl.hpp"
#include "d3d9_state_defaults.hpp"
#include "d3d9_texture.hpp"
#include "d3d9_vertex_declaration.hpp"
#include <bitset>
#include <map>
#include <set>

namespace dxmt {

inline constexpr unsigned kD3D9StreamCount = 16;
inline constexpr unsigned kD3D9TransformCount = 512;
inline constexpr unsigned kD3D9ClipPlaneCount = 6;

struct D3D9StreamSource {
  Com<MTLD3D9VertexBuffer, false> buffer;
  UINT offset = 0;
  UINT stride = 0;
  UINT frequency = 1;
};

// One stage's shader constants, as SetVertexShaderConstantF/I/B and the pixel ones set them.
template <unsigned FloatCount> struct D3D9ShaderConstants {
  float f[FloatCount][4];
  int32_t i[kD3D9ShaderIntConstants][4];
  BOOL b[kD3D9ShaderBoolConstants];
};

template <unsigned FloatCount> struct D3D9ShaderConstantMask {
  std::bitset<FloatCount> f;
  std::bitset<kD3D9ShaderIntConstants> i;
  std::bitset<kD3D9ShaderBoolConstants> b;

  void
  setAll() {
    f.set();
    i.set();
    b.set();
  }
};

struct D3D9Light {
  D3DLIGHT9 light;
  bool enabled;
};

// Everything SetRenderState, SetTexture and the other state setters change, as one value: the
// device holds the current one and state blocks hold captured ones.
struct D3D9State {
  DWORD render_states[kD3D9RenderStateCount];
  DWORD texture_stage_states[kD3D9TextureStageCount][kD3D9TextureStageStateCount];
  DWORD sampler_states[kD3D9SamplerCount][kD3D9SamplerStateCount];
  D3DMATRIX transforms[kD3D9TransformCount];
  D3DVIEWPORT9 viewport;
  RECT scissor;
  D3DMATERIAL9 material;
  std::map<DWORD, D3D9Light> lights;
  float clip_planes[kD3D9ClipPlaneCount][4];
  D3D9TextureRef textures[kD3D9SamplerCount];
  D3D9StreamSource streams[kD3D9StreamCount];
  Com<MTLD3D9IndexBuffer, false> indices;
  Com<MTLD3D9VertexDeclaration, false> declaration;
  DWORD fvf;
  Com<MTLD3D9VertexShader, false> vertex_shader;
  Com<MTLD3D9PixelShader, false> pixel_shader;
  D3D9ShaderConstants<kD3D9VSFloatConstants> vs_constants;
  D3D9ShaderConstants<kD3D9PSFloatConstants> ps_constants;

  // The state a device starts with and returns to on Reset; `d3d8` takes D3D8's defaults.
  void reset(bool auto_depth_stencil, const D3DVIEWPORT9 &full_viewport, bool d3d8);
};

// Which parts of a D3D9State a state block holds.
struct D3D9StateMask {
  std::bitset<kD3D9RenderStateCount> render_states;
  std::bitset<kD3D9TextureStageStateCount> texture_stage_states[kD3D9TextureStageCount];
  std::bitset<kD3D9SamplerStateCount> sampler_states[kD3D9SamplerCount];
  std::bitset<kD3D9TransformCount> transforms;
  bool viewport = false;
  bool scissor = false;
  bool material = false;
  std::bitset<kD3D9ClipPlaneCount> clip_planes;
  std::bitset<kD3D9SamplerCount> textures;
  std::bitset<kD3D9StreamCount> streams;
  std::bitset<kD3D9StreamCount> stream_frequencies;
  bool indices = false;
  bool declaration = false;
  bool vertex_shader = false;
  bool pixel_shader = false;
  D3D9ShaderConstantMask<kD3D9VSFloatConstants> vs_constants;
  D3D9ShaderConstantMask<kD3D9PSFloatConstants> ps_constants;
  // lights by index; `all_lights` takes every light the device has when captured
  bool all_lights = false;
  std::set<DWORD> lights;

  // The predefined masks of CreateStateBlock.
  static D3D9StateMask forType(D3DSTATEBLOCKTYPE type);
};

// Copies the masked parts of `from` into `to`.
void D3D9CopyState(const D3D9StateMask &mask, const D3D9State &from, D3D9State &to);

} // namespace dxmt

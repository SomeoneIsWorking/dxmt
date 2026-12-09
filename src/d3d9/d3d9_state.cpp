#include "d3d9_state.hpp"
#include <cstring>
#include <span>

namespace dxmt {

void
D3D9State::reset(bool auto_depth_stencil, const D3DVIEWPORT9 &full_viewport, bool d3d8) {
  D3D9InitDefaultState({render_states, texture_stage_states, sampler_states}, auto_depth_stencil, d3d8);
  for (auto &m : transforms) {
    m = {};
    m._11 = m._22 = m._33 = m._44 = 1.0f;
  }
  viewport = full_viewport;
  scissor = {LONG(full_viewport.X), LONG(full_viewport.Y), LONG(full_viewport.X + full_viewport.Width),
             LONG(full_viewport.Y + full_viewport.Height)};
  material = {};
  lights.clear();
  std::memset(clip_planes, 0, sizeof(clip_planes));
  for (auto &texture : textures)
    texture.reset(nullptr, nullptr);
  for (auto &stream : streams)
    stream = {};
  indices = nullptr;
  declaration = nullptr;
  fvf = 0;
  vertex_shader = nullptr;
  pixel_shader = nullptr;
  std::memset(&vs_constants, 0, sizeof(vs_constants));
  std::memset(&ps_constants, 0, sizeof(ps_constants));
}

// Render states D3DSBT_PIXELSTATE captures.
static constexpr D3DRENDERSTATETYPE kPixelRenderStates[] = {
    D3DRS_ZENABLE,
    D3DRS_FILLMODE,
    D3DRS_SHADEMODE,
    D3DRS_ZWRITEENABLE,
    D3DRS_ALPHATESTENABLE,
    D3DRS_LASTPIXEL,
    D3DRS_SRCBLEND,
    D3DRS_DESTBLEND,
    D3DRS_ZFUNC,
    D3DRS_ALPHAREF,
    D3DRS_ALPHAFUNC,
    D3DRS_DITHERENABLE,
    D3DRS_FOGSTART,
    D3DRS_FOGEND,
    D3DRS_FOGDENSITY,
    D3DRS_ALPHABLENDENABLE,
    D3DRS_DEPTHBIAS,
    D3DRS_STENCILENABLE,
    D3DRS_STENCILFAIL,
    D3DRS_STENCILZFAIL,
    D3DRS_STENCILPASS,
    D3DRS_STENCILFUNC,
    D3DRS_STENCILREF,
    D3DRS_STENCILMASK,
    D3DRS_STENCILWRITEMASK,
    D3DRS_TEXTUREFACTOR,
    D3DRS_WRAP0,
    D3DRS_WRAP1,
    D3DRS_WRAP2,
    D3DRS_WRAP3,
    D3DRS_WRAP4,
    D3DRS_WRAP5,
    D3DRS_WRAP6,
    D3DRS_WRAP7,
    D3DRS_WRAP8,
    D3DRS_WRAP9,
    D3DRS_WRAP10,
    D3DRS_WRAP11,
    D3DRS_WRAP12,
    D3DRS_WRAP13,
    D3DRS_WRAP14,
    D3DRS_WRAP15,
    D3DRS_COLORWRITEENABLE,
    D3DRS_BLENDOP,
    D3DRS_SCISSORTESTENABLE,
    D3DRS_SLOPESCALEDEPTHBIAS,
    D3DRS_ANTIALIASEDLINEENABLE,
    D3DRS_TWOSIDEDSTENCILMODE,
    D3DRS_CCW_STENCILFAIL,
    D3DRS_CCW_STENCILZFAIL,
    D3DRS_CCW_STENCILPASS,
    D3DRS_CCW_STENCILFUNC,
    D3DRS_COLORWRITEENABLE1,
    D3DRS_COLORWRITEENABLE2,
    D3DRS_COLORWRITEENABLE3,
    D3DRS_BLENDFACTOR,
    D3DRS_SRGBWRITEENABLE,
    D3DRS_SEPARATEALPHABLENDENABLE,
    D3DRS_SRCBLENDALPHA,
    D3DRS_DESTBLENDALPHA,
    D3DRS_BLENDOPALPHA,
};

// Render states D3DSBT_VERTEXSTATE captures.
static constexpr D3DRENDERSTATETYPE kVertexRenderStates[] = {
    D3DRS_CULLMODE,
    D3DRS_FOGENABLE,
    D3DRS_FOGCOLOR,
    D3DRS_FOGTABLEMODE,
    D3DRS_FOGSTART,
    D3DRS_FOGEND,
    D3DRS_FOGDENSITY,
    D3DRS_RANGEFOGENABLE,
    D3DRS_AMBIENT,
    D3DRS_COLORVERTEX,
    D3DRS_FOGVERTEXMODE,
    D3DRS_CLIPPING,
    D3DRS_LIGHTING,
    D3DRS_LOCALVIEWER,
    D3DRS_EMISSIVEMATERIALSOURCE,
    D3DRS_AMBIENTMATERIALSOURCE,
    D3DRS_DIFFUSEMATERIALSOURCE,
    D3DRS_SPECULARMATERIALSOURCE,
    D3DRS_VERTEXBLEND,
    D3DRS_CLIPPLANEENABLE,
    D3DRS_POINTSIZE,
    D3DRS_POINTSIZE_MIN,
    D3DRS_POINTSPRITEENABLE,
    D3DRS_POINTSCALEENABLE,
    D3DRS_POINTSCALE_A,
    D3DRS_POINTSCALE_B,
    D3DRS_POINTSCALE_C,
    D3DRS_MULTISAMPLEANTIALIAS,
    D3DRS_MULTISAMPLEMASK,
    D3DRS_PATCHEDGESTYLE,
    D3DRS_POINTSIZE_MAX,
    D3DRS_INDEXEDVERTEXBLENDENABLE,
    D3DRS_TWEENFACTOR,
    D3DRS_POSITIONDEGREE,
    D3DRS_NORMALDEGREE,
    D3DRS_MINTESSELLATIONLEVEL,
    D3DRS_MAXTESSELLATIONLEVEL,
    D3DRS_ADAPTIVETESS_X,
    D3DRS_ADAPTIVETESS_Y,
    D3DRS_ADAPTIVETESS_Z,
    D3DRS_ADAPTIVETESS_W,
    D3DRS_ENABLEADAPTIVETESSELLATION,
    D3DRS_NORMALIZENORMALS,
    D3DRS_SPECULARENABLE,
    D3DRS_SHADEMODE,
};

template <unsigned FloatCount>
static void
CopyConstants(
    const D3D9ShaderConstantMask<FloatCount> &mask, const D3D9ShaderConstants<FloatCount> &from,
    D3D9ShaderConstants<FloatCount> &to
) {
  for (unsigned n = 0; n < FloatCount; n++) {
    if (mask.f.test(n))
      std::memcpy(to.f[n], from.f[n], sizeof(from.f[n]));
  }
  for (unsigned n = 0; n < kD3D9ShaderIntConstants; n++) {
    if (mask.i.test(n))
      std::memcpy(to.i[n], from.i[n], sizeof(from.i[n]));
  }
  for (unsigned n = 0; n < kD3D9ShaderBoolConstants; n++) {
    if (mask.b.test(n))
      to.b[n] = from.b[n];
  }
}

D3D9StateMask
D3D9StateMask::forType(D3DSTATEBLOCKTYPE type) {
  D3D9StateMask mask;
  bool all = type == D3DSBT_ALL;
  bool pixel = all || type == D3DSBT_PIXELSTATE;
  bool vertex = all || type == D3DSBT_VERTEXSTATE;

  if (all) {
    mask.render_states.set();
  } else {
    for (auto rs : pixel ? std::span<const D3DRENDERSTATETYPE>(kPixelRenderStates)
                                : std::span<const D3DRENDERSTATETYPE>(kVertexRenderStates))
      mask.render_states.set(rs);
  }
  for (unsigned stage = 0; stage < kD3D9TextureStageCount; stage++) {
    for (unsigned tss = 1; tss < kD3D9TextureStageStateCount; tss++) {
      bool vertex_tss = tss == D3DTSS_TEXCOORDINDEX || tss == D3DTSS_TEXTURETRANSFORMFLAGS;
      if (vertex_tss ? vertex : pixel)
        mask.texture_stage_states[stage].set(tss);
    }
  }
  for (unsigned sampler = 0; sampler < kD3D9SamplerCount; sampler++) {
    for (unsigned ss = 1; ss < kD3D9SamplerStateCount; ss++) {
      if (ss == D3DSAMP_DMAPOFFSET ? vertex : pixel)
        mask.sampler_states[sampler].set(ss);
    }
  }
  if (vertex) {
    mask.vertex_shader = true;
    mask.vs_constants.setAll();
    mask.all_lights = true;
    mask.declaration = true;
    mask.stream_frequencies.set();
  }
  if (pixel) {
    mask.pixel_shader = true;
    mask.ps_constants.setAll();
  }
  if (all) {
    mask.transforms.set();
    mask.viewport = true;
    mask.scissor = true;
    mask.material = true;
    mask.clip_planes.set();
    mask.textures.set();
    mask.streams.set();
    mask.indices = true;
  }
  return mask;
}

void
D3D9CopyState(const D3D9StateMask &mask, const D3D9State &from, D3D9State &to) {
  for (unsigned i = 0; i < kD3D9RenderStateCount; i++) {
    if (mask.render_states.test(i))
      to.render_states[i] = from.render_states[i];
  }
  for (unsigned stage = 0; stage < kD3D9TextureStageCount; stage++) {
    for (unsigned i = 0; i < kD3D9TextureStageStateCount; i++) {
      if (mask.texture_stage_states[stage].test(i))
        to.texture_stage_states[stage][i] = from.texture_stage_states[stage][i];
    }
  }
  for (unsigned sampler = 0; sampler < kD3D9SamplerCount; sampler++) {
    for (unsigned i = 0; i < kD3D9SamplerStateCount; i++) {
      if (mask.sampler_states[sampler].test(i))
        to.sampler_states[sampler][i] = from.sampler_states[sampler][i];
    }
  }
  for (unsigned i = 0; i < kD3D9TransformCount; i++) {
    if (mask.transforms.test(i))
      to.transforms[i] = from.transforms[i];
  }
  if (mask.viewport)
    to.viewport = from.viewport;
  if (mask.scissor)
    to.scissor = from.scissor;
  if (mask.material)
    to.material = from.material;
  if (mask.all_lights) {
    for (auto &[index, light] : from.lights)
      to.lights[index] = light;
  } else {
    for (DWORD index : mask.lights) {
      auto it = from.lights.find(index);
      if (it != from.lights.end())
        to.lights[index] = it->second;
    }
  }
  for (unsigned i = 0; i < kD3D9ClipPlaneCount; i++) {
    if (mask.clip_planes.test(i))
      std::memcpy(to.clip_planes[i], from.clip_planes[i], sizeof(from.clip_planes[i]));
  }
  for (unsigned i = 0; i < kD3D9SamplerCount; i++) {
    if (mask.textures.test(i))
      to.textures[i] = from.textures[i];
  }
  for (unsigned i = 0; i < kD3D9StreamCount; i++) {
    if (mask.streams.test(i)) {
      to.streams[i].buffer = from.streams[i].buffer;
      to.streams[i].offset = from.streams[i].offset;
      to.streams[i].stride = from.streams[i].stride;
    }
    if (mask.stream_frequencies.test(i))
      to.streams[i].frequency = from.streams[i].frequency;
  }
  if (mask.indices)
    to.indices = from.indices;
  if (mask.declaration) {
    to.declaration = from.declaration;
    to.fvf = from.fvf;
  }
  if (mask.vertex_shader)
    to.vertex_shader = from.vertex_shader;
  if (mask.pixel_shader)
    to.pixel_shader = from.pixel_shader;
  CopyConstants(mask.vs_constants, from.vs_constants, to.vs_constants);
  CopyConstants(mask.ps_constants, from.ps_constants, to.ps_constants);
}

} // namespace dxmt

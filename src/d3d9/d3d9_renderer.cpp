#include "d3d9_renderer.hpp"
#include "d3d9_device.hpp"
#include "d3d9_math.hpp"
#include <array>
#include <cmath>
#include <cstring>

namespace dxmt {

bool
D3D9FormatHasNoAlpha(D3DFORMAT format) {
  switch (format) {
  case D3DFMT_X8R8G8B8:
  case D3DFMT_X8B8G8R8:
  case D3DFMT_X1R5G5B5:
  case D3DFMT_X4R4G4B4:
  case D3DFMT_R5G6B5:
  case D3DFMT_L8:
    return true;
  default:
    return false;
  }
}

namespace {

float
FloatBits(DWORD v) {
  float f;
  std::memcpy(&f, &v, sizeof(f));
  return f;
}

void
ColorToFloat4(D3DCOLOR c, float out[4]) {
  out[0] = ((c >> 16) & 0xff) / 255.0f;
  out[1] = ((c >> 8) & 0xff) / 255.0f;
  out[2] = (c & 0xff) / 255.0f;
  out[3] = ((c >> 24) & 0xff) / 255.0f;
}

void
ValueToFloat4(const D3DCOLORVALUE &c, float out[4]) {
  out[0] = c.r;
  out[1] = c.g;
  out[2] = c.b;
  out[3] = c.a;
}

WMTCompareFunction
CompareFunction(DWORD func) {
  if (func < D3DCMP_NEVER || func > D3DCMP_ALWAYS)
    return WMTCompareFunctionAlways;
  return WMTCompareFunction(func - D3DCMP_NEVER);
}

WMTStencilOperation
StencilOperation(DWORD op) {
  if (op < D3DSTENCILOP_KEEP || op > D3DSTENCILOP_DECR)
    return WMTStencilOperationKeep;
  return WMTStencilOperation(op - D3DSTENCILOP_KEEP);
}

// `no_alpha`: the target keeps no alpha, so destination alpha reads as 1.
WMTBlendFactor
BlendFactor(DWORD blend, bool no_alpha) {
  switch (blend) {
  case D3DBLEND_ZERO:
    return WMTBlendFactorZero;
  case D3DBLEND_ONE:
    return WMTBlendFactorOne;
  case D3DBLEND_SRCCOLOR:
    return WMTBlendFactorSourceColor;
  case D3DBLEND_INVSRCCOLOR:
    return WMTBlendFactorOneMinusSourceColor;
  case D3DBLEND_SRCALPHA:
    return WMTBlendFactorSourceAlpha;
  case D3DBLEND_INVSRCALPHA:
    return WMTBlendFactorOneMinusSourceAlpha;
  case D3DBLEND_DESTALPHA:
    return no_alpha ? WMTBlendFactorOne : WMTBlendFactorDestinationAlpha;
  case D3DBLEND_INVDESTALPHA:
    return no_alpha ? WMTBlendFactorZero : WMTBlendFactorOneMinusDestinationAlpha;
  case D3DBLEND_DESTCOLOR:
    return WMTBlendFactorDestinationColor;
  case D3DBLEND_INVDESTCOLOR:
    return WMTBlendFactorOneMinusDestinationColor;
  case D3DBLEND_SRCALPHASAT:
    return WMTBlendFactorSourceAlphaSaturated;
  case D3DBLEND_BLENDFACTOR:
    return WMTBlendFactorBlendColor;
  case D3DBLEND_INVBLENDFACTOR:
    return WMTBlendFactorOneMinusBlendColor;
  case D3DBLEND_SRCCOLOR2:
    return WMTBlendFactorSource1Color;
  case D3DBLEND_INVSRCCOLOR2:
    return WMTBlendFactorOneMinusSource1Color;
  default:
    return WMTBlendFactorOne;
  }
}

WMTBlendOperation
BlendOperation(DWORD op) {
  switch (op) {
  case D3DBLENDOP_SUBTRACT:
    return WMTBlendOperationSubtract;
  case D3DBLENDOP_REVSUBTRACT:
    return WMTBlendOperationReverseSubtract;
  case D3DBLENDOP_MIN:
    return WMTBlendOperationMin;
  case D3DBLENDOP_MAX:
    return WMTBlendOperationMax;
  default:
    return WMTBlendOperationAdd;
  }
}

// Which of arg0, arg1 and arg2 an operation reads.
uint32_t
OpArgMask(DWORD op) {
  switch (op) {
  case D3DTOP_DISABLE:
    return 0;
  case D3DTOP_SELECTARG1:
    return 0b010;
  case D3DTOP_SELECTARG2:
    return 0b100;
  case D3DTOP_MULTIPLYADD:
  case D3DTOP_LERP:
    return 0b111;
  default:
    return 0b110;
  }
}

bool
OpReadsTextureAlpha(DWORD op) {
  return op == D3DTOP_BLENDTEXTUREALPHA || op == D3DTOP_BLENDTEXTUREALPHAPM;
}

uint8_t
ComponentCount(uint8_t type) {
  switch (type) {
  case D3DDECLTYPE_FLOAT1:
    return 1;
  case D3DDECLTYPE_FLOAT3:
  case D3DDECLTYPE_UDEC3:
  case D3DDECLTYPE_DEC3N:
    return 3;
  case D3DDECLTYPE_FLOAT4:
  case D3DDECLTYPE_D3DCOLOR:
  case D3DDECLTYPE_UBYTE4:
  case D3DDECLTYPE_UBYTE4N:
  case D3DDECLTYPE_SHORT4:
  case D3DDECLTYPE_SHORT4N:
  case D3DDECLTYPE_USHORT4N:
  case D3DDECLTYPE_FLOAT16_4:
    return 4;
  default:
    return 2;
  }
}

bool
PrimitiveVertexCount(D3DPRIMITIVETYPE type, UINT count, UINT &vertices, WMTPrimitiveType &metal_type) {
  switch (type) {
  case D3DPT_POINTLIST:
    vertices = count;
    metal_type = WMTPrimitiveTypePoint;
    return true;
  case D3DPT_LINELIST:
    vertices = count * 2;
    metal_type = WMTPrimitiveTypeLine;
    return true;
  case D3DPT_LINESTRIP:
    vertices = count + 1;
    metal_type = WMTPrimitiveTypeLineStrip;
    return true;
  case D3DPT_TRIANGLELIST:
    vertices = count * 3;
    metal_type = WMTPrimitiveTypeTriangle;
    return true;
  case D3DPT_TRIANGLESTRIP:
  case D3DPT_TRIANGLEFAN:
    vertices = count + 2;
    metal_type = type == D3DPT_TRIANGLEFAN ? WMTPrimitiveTypeTriangle : WMTPrimitiveTypeTriangleStrip;
    return true;
  default:
    return false;
  }
}

struct VertexBinding {
  Rc<Buffer> buffer; // a vertex buffer, or
  WMT::Buffer staging; // staged user-pointer data
  uint64_t offset;
  uint32_t length;
};

struct BoundTexture {
  Rc<Texture> texture;
  TextureViewKey view;
};

struct IndexBinding {
  Rc<Buffer> buffer;
  WMT::Buffer staging;
  uint64_t offset = 0;
  uint32_t length = 0;
  WMTIndexType type = WMTIndexTypeUInt16;
};

} // namespace

D3D9Renderer::D3D9Renderer(MTLD3D9Device *device) : device_(device), pipelines_(device->mtlDevice(), device->trace()) {}

bool
D3D9Renderer::srgbWrite(const D3D9State *state, const D3D9DrawTargets &targets) const {
  return state && state->render_states[D3DRS_SRGBWRITEENABLE] && targets.color &&
         targets.color->image()->hasSrgb();
}

void
D3D9Renderer::beginPass(const D3D9DrawTargets &targets, bool srgb_write) {
  D3D9RenderTargets rt;
  if (targets.color) {
    rt.color = targets.color->texture();
    rt.color_view = targets.color->image()->view(targets.color->subresource(), srgb_write);
  }
  if (targets.depth && targets.depth->texture()) {
    auto &format = targets.depth->image()->format();
    rt.depth = targets.depth->texture();
    rt.depth_view = targets.depth->view();
    rt.depth_planes = (format.depth ? 1 : 0) | (format.stencil ? 2 : 0);
  }
  device_->stream().beginRender(rt);
}

D3D9OutputKey
D3D9Renderer::outputKey(
    const D3D9State *state, const D3D9DrawTargets &targets, bool write_color, bool srgb_write
) const {
  D3D9OutputKey key;
  std::memset(&key, 0, sizeof(key));
  key.color_format = targets.color ? targets.color->texture()->pixelFormat() : WMTPixelFormatInvalid;
  if (srgb_write)
    key.color_format = D3D9SrgbPixelFormat(key.color_format);
  if (targets.depth && targets.depth->texture()) {
    auto &format = targets.depth->image()->format();
    if (format.depth)
      key.depth_format = format.pixel_format;
    if (format.stencil)
      key.stencil_format = format.pixel_format;
  }
  bool no_alpha = targets.color && D3D9FormatHasNoAlpha(targets.color->image()->desc().format);
  key.src_rgb = key.src_alpha = WMTBlendFactorOne;
  key.dst_rgb = key.dst_alpha = WMTBlendFactorZero;
  key.op_rgb = key.op_alpha = WMTBlendOperationAdd;
  key.write_mask = write_color ? WMTColorWriteMaskAll : WMTColorWriteMaskNone;
  if (state && write_color) {
    auto &rs = state->render_states;
    DWORD mask = rs[D3DRS_COLORWRITEENABLE];
    key.write_mask = ((mask & D3DCOLORWRITEENABLE_RED) ? WMTColorWriteMaskRed : 0) |
                     ((mask & D3DCOLORWRITEENABLE_GREEN) ? WMTColorWriteMaskGreen : 0) |
                     ((mask & D3DCOLORWRITEENABLE_BLUE) ? WMTColorWriteMaskBlue : 0) |
                     ((mask & D3DCOLORWRITEENABLE_ALPHA) ? WMTColorWriteMaskAlpha : 0);
    if (rs[D3DRS_ALPHABLENDENABLE]) {
      key.blend_enable = 1;
      DWORD src = rs[D3DRS_SRCBLEND], dst = rs[D3DRS_DESTBLEND];
      if (src == D3DBLEND_BOTHSRCALPHA) {
        src = D3DBLEND_SRCALPHA;
        dst = D3DBLEND_INVSRCALPHA;
      } else if (src == D3DBLEND_BOTHINVSRCALPHA) {
        src = D3DBLEND_INVSRCALPHA;
        dst = D3DBLEND_SRCALPHA;
      }
      key.src_rgb = BlendFactor(src, no_alpha);
      key.dst_rgb = BlendFactor(dst, no_alpha);
      key.op_rgb = BlendOperation(rs[D3DRS_BLENDOP]);
      if (rs[D3DRS_SEPARATEALPHABLENDENABLE]) {
        key.src_alpha = BlendFactor(rs[D3DRS_SRCBLENDALPHA], no_alpha);
        key.dst_alpha = BlendFactor(rs[D3DRS_DESTBLENDALPHA], no_alpha);
        key.op_alpha = BlendOperation(rs[D3DRS_BLENDOPALPHA]);
      } else {
        key.src_alpha = key.src_rgb;
        key.dst_alpha = key.dst_rgb;
        key.op_alpha = key.op_rgb;
      }
    }
  }
  // A target without alpha keeps alpha at 1, so blending with destination alpha stays right.
  if (no_alpha)
    key.write_mask &= ~WMTColorWriteMaskAlpha;
  return key;
}

bool
D3D9Renderer::buildKey(
    const D3D9State &state, const MTLD3D9VertexDeclaration &decl, const D3D9DrawCall &call, D3D9FFKey &key
) const {
  std::memset(&key, 0, sizeof(key));
  auto unused = [](D3D9VertexInput &input) { input.type = D3DDECLTYPE_UNUSED; };
  unused(key.position);
  unused(key.normal);
  unused(key.color[0]);
  unused(key.color[1]);
  unused(key.psize);
  for (auto &tc : key.texcoord)
    unused(tc);
  for (auto &e : decl.elements()) {
    D3D9VertexInput input = {uint8_t(e.Stream), uint8_t(e.Type), e.Offset};
    switch (e.Usage) {
    case D3DDECLUSAGE_POSITIONT:
      if (e.UsageIndex == 0) {
        key.position = input;
        key.pretransformed = 1;
      }
      break;
    case D3DDECLUSAGE_POSITION:
      if (e.UsageIndex == 0)
        key.position = input;
      break;
    case D3DDECLUSAGE_NORMAL:
      if (e.UsageIndex == 0)
        key.normal = input;
      break;
    case D3DDECLUSAGE_COLOR:
      if (e.UsageIndex < 2)
        key.color[e.UsageIndex] = input;
      break;
    case D3DDECLUSAGE_PSIZE:
      if (e.UsageIndex == 0)
        key.psize = input;
      break;
    case D3DDECLUSAGE_TEXCOORD:
      if (e.UsageIndex < 8)
        key.texcoord[e.UsageIndex] = input;
      break;
    default:
      break;
    }
  }
  // a vertex shader reads whatever the layout has
  if (key.position.type == D3DDECLTYPE_UNUSED && !state.vertex_shader)
    return false;

  auto &rs = state.render_states;
  key.lighting = rs[D3DRS_LIGHTING] && !key.pretransformed;
  key.normalize_normals = rs[D3DRS_NORMALIZENORMALS] && !key.pretransformed;
  key.specular_enable = rs[D3DRS_SPECULARENABLE] != 0;
  if (key.lighting) {
    key.local_viewer = rs[D3DRS_LOCALVIEWER] != 0;
    key.color_vertex = rs[D3DRS_COLORVERTEX] != 0;
    key.diffuse_source = uint8_t(rs[D3DRS_DIFFUSEMATERIALSOURCE]);
    key.ambient_source = uint8_t(rs[D3DRS_AMBIENTMATERIALSOURCE]);
    key.specular_source = uint8_t(rs[D3DRS_SPECULARMATERIALSOURCE]);
    key.emissive_source = uint8_t(rs[D3DRS_EMISSIVEMATERIALSOURCE]);
    for (auto &[index, light] : state.lights) {
      if (!light.enabled || key.light_count == kD3D9FFLightCount)
        continue;
      key.light_types[key.light_count++] = uint8_t(light.light.Type);
    }
  }
  if (rs[D3DRS_FOGENABLE]) {
    key.fog_enable = 1;
    key.fog_table_mode = uint8_t(rs[D3DRS_FOGTABLEMODE]);
    if (!key.pretransformed && key.fog_table_mode == D3DFOG_NONE) {
      key.fog_vertex_mode = uint8_t(rs[D3DRS_FOGVERTEXMODE]);
      key.range_fog = rs[D3DRS_RANGEFOGENABLE] != 0;
    }
  }
  key.flat_shading = rs[D3DRS_SHADEMODE] == D3DSHADE_FLAT;
  key.points = call.type == D3DPT_POINTLIST;
  if (!key.pretransformed)
    key.clip_planes = uint8_t(rs[D3DRS_CLIPPLANEENABLE] & 0x3f);
  if (rs[D3DRS_ALPHATESTENABLE])
    key.alpha_func = uint8_t(rs[D3DRS_ALPHAFUNC]);

  auto write_coord = [&](uint32_t n) {
    auto &tss = state.texture_stage_states[n];
    DWORD tci = tss[D3DTSS_TEXCOORDINDEX];
    auto &coord = key.coords[n];
    coord.written = 1;
    coord.index = uint8_t(tci & 7);
    coord.gen = uint8_t(tci >> 16);
    coord.transform_flags = uint8_t(tss[D3DTSS_TEXTURETRANSFORMFLAGS]);
    coord.components = ComponentCount(key.texcoord[coord.index].type);
  };
  // A pixel shader reads coordinates whatever the fixed-function stages do with theirs.
  if (state.pixel_shader && !state.vertex_shader) {
    for (uint32_t n = 0; n < kD3D9FFStageCount; n++) {
      DWORD tci = state.texture_stage_states[n][D3DTSS_TEXCOORDINDEX];
      if ((tci >> 16) || key.texcoord[tci & 7].type != D3DDECLTYPE_UNUSED)
        write_coord(n);
    }
  }

  // A stage that reads D3DTA_TEXTURE in its color arguments without a texture bound ends the
  // chain, as on hardware: an untextured draw left on the default MODULATE shows its diffuse.
  for (uint32_t i = 0; i < kD3D9FFStageCount; i++) {
    auto &tss = state.texture_stage_states[i];
    DWORD color_op = tss[D3DTSS_COLOROP];
    if (color_op == D3DTOP_DISABLE)
      break;
    auto texture = state.textures[i].get();
    bool texture_usable = texture && texture->image()->texture();
    uint32_t color_mask = OpArgMask(color_op);
    DWORD alpha_op = tss[D3DTSS_ALPHAOP];
    uint32_t alpha_mask = OpArgMask(alpha_op);
    const D3DTEXTURESTAGESTATETYPE color_args[3] = {D3DTSS_COLORARG0, D3DTSS_COLORARG1, D3DTSS_COLORARG2};
    const D3DTEXTURESTAGESTATETYPE alpha_args[3] = {D3DTSS_ALPHAARG0, D3DTSS_ALPHAARG1, D3DTSS_ALPHAARG2};
    bool reads_texture = OpReadsTextureAlpha(color_op) || OpReadsTextureAlpha(alpha_op);
    bool color_reads_texture = false;
    for (uint32_t a = 0; a < 3; a++) {
      if ((color_mask & (1u << a)) && (tss[color_args[a]] & D3DTA_SELECTMASK) == D3DTA_TEXTURE)
        color_reads_texture = true;
      if ((alpha_mask & (1u << a)) && (tss[alpha_args[a]] & D3DTA_SELECTMASK) == D3DTA_TEXTURE)
        reads_texture = true;
    }
    if (color_reads_texture && !texture_usable)
      break;
    reads_texture |= color_reads_texture;

    auto &stage = key.stages[i];
    stage.color_op = uint8_t(color_op);
    stage.alpha_op = uint8_t(alpha_op);
    for (uint32_t a = 0; a < 3; a++) {
      stage.color_arg[a] = (color_mask & (1u << a)) ? uint8_t(tss[color_args[a]]) : uint8_t(D3DTA_CURRENT);
      stage.alpha_arg[a] = (alpha_mask & (1u << a)) ? uint8_t(tss[alpha_args[a]]) : uint8_t(D3DTA_CURRENT);
    }
    stage.result_temp = tss[D3DTSS_RESULTARG] == D3DTA_TEMP;

    if (reads_texture && texture_usable) {
      stage.sampler = D3D9MakeSamplerKey(*texture->image(), state.sampler_states[i]);
      write_coord(i);
    }
    key.stage_count = uint8_t(i + 1);
  }
  // The last stage always writes the current color.
  if (key.stage_count)
    key.stages[key.stage_count - 1].result_temp = 0;
  return true;
}

D3D9VSKey
D3D9Renderer::vertexShaderKey(
    const D3D9State &state, const MTLD3D9VertexDeclaration &decl, const D3D9FFKey &ff, const MTLD3D9VertexShader &vs
) const {
  D3D9VSKey key = {};
  for (auto &input : key.inputs)
    input.type = D3DDECLTYPE_UNUSED;
  for (auto &in : D3D9VertexShaderInputs(vs.program())) {
    for (auto &e : decl.elements()) {
      if (e.Usage == in.usage && e.UsageIndex == in.index) {
        key.inputs[in.reg] = {uint8_t(e.Stream), uint8_t(e.Type), e.Offset};
        break;
      }
    }
  }
  auto &rs = state.render_states;
  key.points = ff.points;
  key.clip_planes = uint8_t(rs[D3DRS_CLIPPLANEENABLE] & 0x3f);
  key.fog_table = rs[D3DRS_FOGENABLE] && rs[D3DRS_FOGTABLEMODE] != D3DFOG_NONE;
  for (uint32_t i = 0; i < kD3D9VSSamplers; i++) {
    auto texture = state.textures[kD3D9VertexSamplerSlot + i].get();
    if (texture && texture->image()->texture())
      key.samplers[i] = D3D9MakeSamplerKey(*texture->image(), state.sampler_states[kD3D9VertexSamplerSlot + i]);
  }
  return key;
}

D3D9PSKey
D3D9Renderer::pixelShaderKey(const D3D9State &state, const D3D9ShaderSemantics &linked) const {
  D3D9PSKey key = {};
  for (uint32_t i = 0; i < kD3D9PSSamplers; i++) {
    auto texture = state.textures[i].get();
    if (texture && texture->image()->texture())
      key.samplers[i] = D3D9MakeSamplerKey(*texture->image(), state.sampler_states[i]);
  }
  for (uint32_t i = 0; i < 8; i++) {
    DWORD flags = state.texture_stage_states[i][D3DTSS_TEXTURETRANSFORMFLAGS];
    if (flags & D3DTTFF_PROJECTED) {
      DWORD count = flags & ~DWORD(D3DTTFF_PROJECTED);
      key.projected[i] = uint8_t(count >= 2 && count <= 4 ? count - 1 : 3);
    }
  }
  auto &rs = state.render_states;
  if (rs[D3DRS_ALPHATESTENABLE])
    key.alpha_func = uint8_t(rs[D3DRS_ALPHAFUNC]);
  key.fog_enable = rs[D3DRS_FOGENABLE] != 0;
  key.fog_table_mode = uint8_t(rs[D3DRS_FOGTABLEMODE]);
  key.flat = rs[D3DRS_SHADEMODE] == D3DSHADE_FLAT;
  key.linked = linked;
  return key;
}

std::pair<WMT::Buffer, uint64_t>
D3D9Renderer::stageVertexConstants(const D3D9State &state, const D3D9FFConstants &ff, bool shader) {
  auto &stream = device_->stream();
  if (!shader)
    return stream.stage(&ff, sizeof(ff), 256);
  D3D9VSConstants c;
  std::memcpy(c.f, state.vs_constants.f, sizeof(c.f));
  std::memcpy(c.i, state.vs_constants.i, sizeof(c.i));
  for (uint32_t n = 0; n < kD3D9ShaderBoolConstants; n++)
    c.b[n] = state.vs_constants.b[n] ? 1 : 0;
  std::memcpy(c.viewport, ff.viewport, sizeof(c.viewport));
  std::memcpy(c.clip_planes, ff.clip_planes, sizeof(c.clip_planes));
  std::memcpy(c.point_size, ff.point_size, sizeof(c.point_size));
  std::memcpy(c.strides, ff.strides, sizeof(c.strides));
  return stream.stage(&c, sizeof(c), 256);
}

std::pair<WMT::Buffer, uint64_t>
D3D9Renderer::stageFragmentConstants(const D3D9State &state, const D3D9FFConstants &ff, bool shader) {
  auto &stream = device_->stream();
  if (!shader)
    return stream.stage(&ff, sizeof(ff), 256);
  D3D9PSConstants c;
  std::memcpy(c.f, state.ps_constants.f, sizeof(c.f));
  std::memcpy(c.i, state.ps_constants.i, sizeof(c.i));
  for (uint32_t n = 0; n < kD3D9ShaderBoolConstants; n++)
    c.b[n] = state.ps_constants.b[n] ? 1 : 0;
  for (uint32_t i = 0; i < 8; i++) {
    auto &tss = state.texture_stage_states[i];
    c.bump_env[i][0] = FloatBits(tss[D3DTSS_BUMPENVMAT00]);
    c.bump_env[i][1] = FloatBits(tss[D3DTSS_BUMPENVMAT01]);
    c.bump_env[i][2] = FloatBits(tss[D3DTSS_BUMPENVMAT10]);
    c.bump_env[i][3] = FloatBits(tss[D3DTSS_BUMPENVMAT11]);
    c.bump_luminance[i][0] = FloatBits(tss[D3DTSS_BUMPENVLSCALE]);
    c.bump_luminance[i][1] = FloatBits(tss[D3DTSS_BUMPENVLOFFSET]);
    c.bump_luminance[i][2] = c.bump_luminance[i][3] = 0.0f;
  }
  for (uint32_t i = 0; i < kD3D9PSSamplers; i++) {
    c.lod_bias[i][0] = FloatBits(state.sampler_states[i][D3DSAMP_MIPMAPLODBIAS]);
    c.lod_bias[i][1] = c.lod_bias[i][2] = c.lod_bias[i][3] = 0.0f;
  }
  std::memcpy(c.alpha_ref, ff.alpha_ref, sizeof(c.alpha_ref));
  std::memcpy(c.fog_color, ff.fog_color, sizeof(c.fog_color));
  std::memcpy(c.fog_params, ff.fog_params, sizeof(c.fog_params));
  return stream.stage(&c, sizeof(c), 256);
}

void
D3D9Renderer::fillConstants(const D3D9State &state, D3D9FFConstants &c) const {
  std::memset(&c, 0, sizeof(c));
  auto &rs = state.render_states;
  const D3DMATRIX &world = state.transforms[D3DTS_WORLD];
  const D3DMATRIX &view = state.transforms[D3DTS_VIEW];
  D3DMATRIX world_view = D3D9Multiply(world, view);
  D3DMATRIX normal = D3D9Transpose(D3D9Inverse(world_view));
  std::memcpy(c.world, &world, sizeof(c.world));
  std::memcpy(c.world_view, &world_view, sizeof(c.world_view));
  std::memcpy(c.projection, &state.transforms[D3DTS_PROJECTION], sizeof(c.projection));
  std::memcpy(c.normal, &normal, sizeof(c.normal));
  for (uint32_t i = 0; i < 8; i++)
    std::memcpy(c.texture[i], &state.transforms[D3DTS_TEXTURE0 + i], sizeof(c.texture[i]));

  auto &vp = state.viewport;
  c.viewport[0] = float(vp.X);
  c.viewport[1] = float(vp.Y);
  c.viewport[2] = float(vp.Width);
  c.viewport[3] = float(vp.Height);
  c.depth_range[0] = vp.MinZ;
  c.depth_range[1] = vp.MaxZ;

  ValueToFloat4(state.material.Diffuse, c.material_diffuse);
  ValueToFloat4(state.material.Ambient, c.material_ambient);
  ValueToFloat4(state.material.Specular, c.material_specular);
  ValueToFloat4(state.material.Emissive, c.material_emissive);
  c.material_power[0] = state.material.Power;
  ColorToFloat4(rs[D3DRS_AMBIENT], c.ambient);

  uint32_t n = 0;
  for (auto &[index, entry] : state.lights) {
    if (!entry.enabled || n == kD3D9FFLightCount)
      continue;
    auto &light = entry.light;
    auto &out = c.lights[n++];
    ValueToFloat4(light.Diffuse, out.diffuse);
    ValueToFloat4(light.Specular, out.specular);
    ValueToFloat4(light.Ambient, out.ambient);
    float position[4] = {light.Position.x, light.Position.y, light.Position.z, 1.0f};
    float direction[4] = {light.Direction.x, light.Direction.y, light.Direction.z, 0.0f};
    D3D9Transform(position, view, out.position);
    D3D9Transform(direction, view, out.direction);
    out.range_falloff_att0_att1[0] = light.Range;
    out.range_falloff_att0_att1[1] = light.Falloff;
    out.range_falloff_att0_att1[2] = light.Attenuation0;
    out.range_falloff_att0_att1[3] = light.Attenuation1;
    out.att2_cos_theta_cos_phi[0] = light.Attenuation2;
    out.att2_cos_theta_cos_phi[1] = std::cos(light.Theta / 2.0f);
    out.att2_cos_theta_cos_phi[2] = std::cos(light.Phi / 2.0f);
  }

  ColorToFloat4(rs[D3DRS_FOGCOLOR], c.fog_color);
  c.fog_params[0] = FloatBits(rs[D3DRS_FOGSTART]);
  c.fog_params[1] = FloatBits(rs[D3DRS_FOGEND]);
  c.fog_params[2] = FloatBits(rs[D3DRS_FOGDENSITY]);
  ColorToFloat4(rs[D3DRS_TEXTUREFACTOR], c.texture_factor);
  for (uint32_t i = 0; i < kD3D9FFStageCount; i++) {
    ColorToFloat4(state.texture_stage_states[i][D3DTSS_CONSTANT], c.stage_constants[i]);
    c.lod_bias[i][0] = FloatBits(state.sampler_states[i][D3DSAMP_MIPMAPLODBIAS]);
  }
  c.alpha_ref[0] = float(rs[D3DRS_ALPHAREF] & 0xff);
  std::memcpy(c.clip_planes, state.clip_planes, sizeof(c.clip_planes));
  c.point_size[0] = FloatBits(rs[D3DRS_POINTSIZE]);
  c.point_size[1] = FloatBits(rs[D3DRS_POINTSIZE_MIN]);
  c.point_size[2] = FloatBits(rs[D3DRS_POINTSIZE_MAX]);
  for (uint32_t i = 0; i < kD3D9StreamCount; i++)
    c.strides[i] = state.streams[i].stride;
}

HRESULT
D3D9Renderer::draw(const D3D9State &state, const D3D9DrawTargets &targets, const D3D9DrawCall &call) {
  auto decl = state.declaration.ptr();
  if (!decl || !targets.color || !targets.color->texture())
    return D3DERR_INVALIDCALL;

  UINT vertex_count;
  WMTPrimitiveType metal_type;
  if (!PrimitiveVertexCount(call.type, call.primitive_count, vertex_count, metal_type))
    return D3DERR_INVALIDCALL;

  D3D9FFKey key;
  if (!buildKey(state, *decl, call, key))
    return D3DERR_INVALIDCALL;

  auto vs = state.vertex_shader.ptr();
  auto ps = state.pixel_shader.ptr();
  auto &rs = state.render_states;
  bool write_color = true;
  bool srgb_write = srgbWrite(&state, targets);
  auto output = outputKey(&state, targets, write_color, srgb_write);
  WMT::RenderPipelineState pso;
  D3D9PSKey ps_key = {};
  D3D9VSKey vs_key = {};
  if (!vs && !ps) {
    pso = pipelines_.fixedFunction(key, output);
  } else {
    if (vs)
      vs_key = vertexShaderKey(state, *decl, key, *vs);
    auto vertex = vs ? pipelines_.vertexShader(*vs, vs_key) : pipelines_.fixedFunctionVertex(key);
    WMT::Function fragment;
    if (ps) {
      ps_key = pixelShaderKey(state, vs ? D3D9VertexShaderOutputs(vs->program()) : D3D9FFVertexOutputs(key));
      fragment = pipelines_.pixelShader(*ps, ps_key);
    } else {
      fragment = pipelines_.fixedFunctionFragment(key);
    }
    pso = pipelines_.pipeline(vertex, fragment, output);
  }
  if (!pso)
    return D3DERR_DRIVERINTERNALERROR;

  // Depth and stencil
  WMTDepthStencilInfo ds;
  std::memset(&ds, 0, sizeof(ds));
  ds.depth_compare_function = WMTCompareFunctionAlways;
  bool has_depth = output.depth_format != WMTPixelFormatInvalid;
  bool has_stencil = output.stencil_format != WMTPixelFormatInvalid;
  if (has_depth && rs[D3DRS_ZENABLE] != D3DZB_FALSE) {
    ds.depth_compare_function = CompareFunction(rs[D3DRS_ZFUNC]);
    ds.depth_write_enabled = rs[D3DRS_ZWRITEENABLE] != 0;
  }
  if (has_stencil && rs[D3DRS_STENCILENABLE]) {
    auto stencil = [&](WMTStencilInfo &info, D3DRENDERSTATETYPE func, D3DRENDERSTATETYPE fail,
                       D3DRENDERSTATETYPE zfail, D3DRENDERSTATETYPE pass) {
      info.enabled = true;
      info.stencil_compare_function = CompareFunction(rs[func]);
      info.stencil_fail_op = StencilOperation(rs[fail]);
      info.depth_fail_op = StencilOperation(rs[zfail]);
      info.depth_stencil_pass_op = StencilOperation(rs[pass]);
      info.read_mask = uint8_t(rs[D3DRS_STENCILMASK]);
      info.write_mask = uint8_t(rs[D3DRS_STENCILWRITEMASK]);
    };
    stencil(ds.front_stencil, D3DRS_STENCILFUNC, D3DRS_STENCILFAIL, D3DRS_STENCILZFAIL, D3DRS_STENCILPASS);
    if (rs[D3DRS_TWOSIDEDSTENCILMODE])
      stencil(
          ds.back_stencil, D3DRS_CCW_STENCILFUNC, D3DRS_CCW_STENCILFAIL, D3DRS_CCW_STENCILZFAIL,
          D3DRS_CCW_STENCILPASS
      );
    else
      ds.back_stencil = ds.front_stencil;
  }
  WMT::DepthStencilState dsso = pipelines_.depthStencil(ds);

  // Rasterizer
  WMTCullMode cull = WMTCullModeNone;
  if (rs[D3DRS_CULLMODE] == D3DCULL_CW)
    cull = WMTCullModeFront;
  else if (rs[D3DRS_CULLMODE] == D3DCULL_CCW)
    cull = WMTCullModeBack;
  WMTTriangleFillMode fill = rs[D3DRS_FILLMODE] == D3DFILL_WIREFRAME ? WMTTriangleFillModeLines : WMTTriangleFillModeFill;
  float depth_scale = output.depth_format == WMTPixelFormatDepth16Unorm ? 65536.0f : 16777216.0f;
  float depth_bias = FloatBits(rs[D3DRS_DEPTHBIAS]) * depth_scale;
  float slope_bias = FloatBits(rs[D3DRS_SLOPESCALEDEPTHBIAS]);

  // Viewport and scissor, inside the render target
  uint32_t rt_width = targets.color->width(), rt_height = targets.color->height();
  auto &vp = state.viewport;
  WMTViewport viewport = {double(vp.X), double(vp.Y), double(vp.Width), double(vp.Height), vp.MinZ, vp.MaxZ};
  RECT scissor = {0, 0, LONG(rt_width), LONG(rt_height)};
  if (rs[D3DRS_SCISSORTESTENABLE]) {
    scissor.left = std::max(scissor.left, state.scissor.left);
    scissor.top = std::max(scissor.top, state.scissor.top);
    scissor.right = std::min(scissor.right, state.scissor.right);
    scissor.bottom = std::min(scissor.bottom, state.scissor.bottom);
  }
  if (scissor.left >= scissor.right || scissor.top >= scissor.bottom || !vp.Width || !vp.Height)
    return D3D_OK;
  WMTScissorRect metal_scissor = {uint64_t(scissor.left), uint64_t(scissor.top), uint64_t(scissor.right - scissor.left),
                                  uint64_t(scissor.bottom - scissor.top)};

  float blend_color[4];
  ColorToFloat4(rs[D3DRS_BLENDFACTOR], blend_color);
  uint8_t stencil_ref = uint8_t(rs[D3DRS_STENCILREF]);

  // Textures: generated mips are brought up to date before the pass opens.
  auto bind = [&](BoundTexture &bound, uint32_t slot) {
    auto texture = state.textures[slot].get();
    texture->prepareForSampling(device_);
    bound.texture = texture->image()->texture();
    bound.view = texture->image()->sampleView(state.sampler_states[slot][D3DSAMP_SRGBTEXTURE] != 0);
  };
  std::array<BoundTexture, kD3D9PSSamplers> textures;
  for (uint32_t i = 0; i < kD3D9PSSamplers; i++) {
    auto kind = ps ? ps_key.samplers[i].texture
                   : i < key.stage_count ? key.stages[i].sampler.texture : D3D9TextureKind::None;
    if (kind != D3D9TextureKind::None)
      bind(textures[i], i);
  }
  std::array<BoundTexture, kD3D9VSSamplers> vertex_textures;
  for (uint32_t i = 0; i < kD3D9VSSamplers; i++) {
    if (vs && vs_key.samplers[i].texture != D3D9TextureKind::None)
      bind(vertex_textures[i], kD3D9VertexSamplerSlot + i);
  }

  auto &stream = device_->stream();
  uint64_t seq = device_->queue().CurrentSeqId();

  // Vertex streams
  std::array<VertexBinding, kD3D9StreamCount> vertex_bindings;
  uint32_t used_streams = 0;
  D3D9FFConstants constants;
  fillConstants(state, constants);
  if (call.up_vertices) {
    uint32_t bytes = call.up_vertex_count * call.up_stride;
    auto [buffer, offset] = stream.stage(call.up_vertices, bytes, 16);
    vertex_bindings[0].staging = buffer;
    vertex_bindings[0].offset = offset;
    vertex_bindings[0].length = bytes;
    used_streams = 1;
    constants.strides[0] = call.up_stride;
  }
  // A stream of the layout with no buffer set reads as zeros, one vertex of them for all.
  uint32_t empty_streams = 0;
  uint32_t empty_bytes = 0;
  for (auto &e : decl->elements()) {
    uint32_t s = e.Stream;
    if (s >= kD3D9StreamCount)
      continue;
    auto &source = state.streams[s];
    if (!(used_streams & (1u << s)) && source.buffer) {
      auto &binding = vertex_bindings[s];
      binding.buffer = source.buffer->buffer();
      binding.offset = source.offset;
      binding.length = source.buffer->desc().Size - std::min(source.offset, source.buffer->desc().Size);
      source.buffer->markUsed(seq);
      used_streams |= 1u << s;
    } else if (!(used_streams & (1u << s))) {
      empty_streams |= 1u << s;
      empty_bytes = std::max(empty_bytes, e.Offset + D3D9DeclTypeSize(e.Type));
    }
  }
  if (empty_streams) {
    std::vector<uint8_t> zeros(empty_bytes);
    auto [buffer, offset] = stream.stage(zeros.data(), empty_bytes, 16);
    for (uint32_t s = 0; s < kD3D9StreamCount; s++) {
      if (!(empty_streams & (1u << s)))
        continue;
      vertex_bindings[s].staging = buffer;
      vertex_bindings[s].offset = offset;
      vertex_bindings[s].length = empty_bytes;
      constants.strides[s] = 0;
    }
    used_streams |= empty_streams;
  }
  auto [vertex_constants_buffer, vertex_constants_offset] = stageVertexConstants(state, constants, vs != nullptr);
  auto [fragment_constants_buffer, fragment_constants_offset] = stageFragmentConstants(state, constants, ps != nullptr);

  // Indices: triangle fans become triangle lists here.
  IndexBinding index;
  uint32_t draw_count = vertex_count;
  bool indexed = call.indexed;
  if (call.type == D3DPT_TRIANGLEFAN) {
    std::vector<uint32_t> list(size_t(call.primitive_count) * 3);
    auto source_index = [&](uint32_t i) -> uint32_t {
      if (!call.indexed)
        return call.start_vertex + i;
      if (call.up_indices) {
        return call.up_index_format == D3DFMT_INDEX32 ? static_cast<const uint32_t *>(call.up_indices)[i]
                                                      : static_cast<const uint16_t *>(call.up_indices)[i];
      }
      auto &ib = state.indices;
      const uint8_t *data = ib->cpuData();
      return ib->desc().Format == D3DFMT_INDEX32
                 ? reinterpret_cast<const uint32_t *>(data)[call.start_index + i]
                 : reinterpret_cast<const uint16_t *>(data)[call.start_index + i];
    };
    if (call.indexed && !call.up_indices && !state.indices)
      return D3DERR_INVALIDCALL;
    for (uint32_t p = 0; p < call.primitive_count; p++) {
      list[p * 3 + 0] = source_index(0);
      list[p * 3 + 1] = source_index(p + 1);
      list[p * 3 + 2] = source_index(p + 2);
    }
    auto [buffer, offset] = stream.stage(list.data(), list.size() * 4, 16);
    index.staging = buffer;
    index.offset = offset;
    index.length = uint32_t(list.size() * 4);
    index.type = WMTIndexTypeUInt32;
    draw_count = uint32_t(list.size());
    indexed = true;
  } else if (call.indexed) {
    if (call.up_indices) {
      uint32_t size = call.up_index_format == D3DFMT_INDEX32 ? 4 : 2;
      auto [buffer, offset] = stream.stage(call.up_indices, vertex_count * size, 16);
      index.staging = buffer;
      index.offset = offset;
      index.length = vertex_count * size;
      index.type = size == 4 ? WMTIndexTypeUInt32 : WMTIndexTypeUInt16;
    } else {
      auto &ib = state.indices;
      if (!ib)
        return D3DERR_INVALIDCALL;
      uint32_t size = ib->desc().Format == D3DFMT_INDEX32 ? 4 : 2;
      index.buffer = ib->buffer();
      index.offset = uint64_t(call.start_index) * size;
      index.length = vertex_count * size;
      index.type = size == 4 ? WMTIndexTypeUInt32 : WMTIndexTypeUInt16;
      ib->markUsed(seq);
    }
  }

  beginPass(targets, srgb_write);
  int32_t base_vertex = call.indexed ? call.base_vertex : 0;
  uint32_t start_vertex = call.indexed || call.up_vertices ? 0 : call.start_vertex;
  WMTPrimitiveType draw_type = metal_type;
  stream.emit([pso = WMT::Reference<WMT::RenderPipelineState>(pso),
               dsso = WMT::Reference<WMT::DepthStencilState>(dsso), stencil_ref, blend_color0 = blend_color[0],
               blend_color1 = blend_color[1], blend_color2 = blend_color[2], blend_color3 = blend_color[3], cull,
               fill, depth_bias, slope_bias, viewport, metal_scissor, textures = std::move(textures),
               vertex_textures = std::move(vertex_textures),
               vertex_bindings = std::move(vertex_bindings), used_streams, vertex_constants_buffer,
               vertex_constants_offset, fragment_constants_buffer, fragment_constants_offset,
               index = std::move(index), indexed, draw_count, start_vertex, base_vertex,
               draw_type](ArgumentEncodingContext &ctx) {
    auto &setpso = ctx.encodeRenderCommand<wmtcmd_render_setpso>();
    setpso.type = WMTRenderCommandSetPSO;
    setpso.pso = pso;

    auto &setds = ctx.encodeRenderCommand<wmtcmd_render_setdepthstencilstate>();
    setds.type = WMTRenderCommandSetDepthStencilState;
    setds.depth_stencil_state = dsso;

    auto &setblend = ctx.encodeRenderCommand<wmtcmd_render_setblendcolor>();
    setblend.type = WMTRenderCommandSetBlendFactorAndStencilRef;
    setblend.red = blend_color0;
    setblend.green = blend_color1;
    setblend.blue = blend_color2;
    setblend.alpha = blend_color3;
    setblend.stencil_ref = stencil_ref;

    auto &setrs = ctx.encodeRenderCommand<wmtcmd_render_setrasterizerstate>();
    setrs.type = WMTRenderCommandSetRasterizerState;
    setrs.fill_mode = fill;
    setrs.cull_mode = cull;
    setrs.depth_clip_mode = WMTDepthClipModeClip;
    setrs.winding = WMTWindingClockwise;
    setrs.depth_bias = depth_bias;
    setrs.scole_scale = slope_bias;
    setrs.depth_bias_clamp = 0;

    auto &setvp = ctx.encodeRenderCommand<wmtcmd_render_setviewport>();
    setvp.type = WMTRenderCommandSetViewport;
    setvp.viewport = viewport;

    auto &setsc = ctx.encodeRenderCommand<wmtcmd_render_setscissorrect>();
    setsc.type = WMTRenderCommandSetScissorRect;
    setsc.scissor_rect = metal_scissor;

    for (uint32_t s = 0; s < kD3D9StreamCount; s++) {
      if (!(used_streams & (1u << s)))
        continue;
      auto &binding = vertex_bindings[s];
      auto &setbuf = ctx.encodeRenderCommand<wmtcmd_render_setbuffer>();
      setbuf.type = WMTRenderCommandSetVertexBuffer;
      setbuf.index = uint8_t(s);
      if (binding.buffer.ptr()) {
        auto [allocation, sub_offset] = ctx.access<PipelineStage::Vertex>(
            binding.buffer, unsigned(binding.offset), binding.length, ResourceAccess::Read
        );
        setbuf.buffer = allocation->buffer();
        setbuf.offset = sub_offset + binding.offset;
      } else {
        setbuf.buffer = binding.staging;
        setbuf.offset = binding.offset;
      }
    }

    auto &setvc = ctx.encodeRenderCommand<wmtcmd_render_setbuffer>();
    setvc.type = WMTRenderCommandSetVertexBuffer;
    setvc.buffer = vertex_constants_buffer;
    setvc.offset = vertex_constants_offset;
    setvc.index = kD3D9FFConstantsSlot;
    auto &setfc = ctx.encodeRenderCommand<wmtcmd_render_setbuffer>();
    setfc.type = WMTRenderCommandSetFragmentBuffer;
    setfc.buffer = fragment_constants_buffer;
    setfc.offset = fragment_constants_offset;
    setfc.index = kD3D9FFConstantsSlot;

    for (uint32_t i = 0; i < kD3D9PSSamplers; i++) {
      if (!textures[i].texture.ptr())
        continue;
      auto &view = ctx.access<PipelineStage::Pixel>(textures[i].texture, textures[i].view, ResourceAccess::Read);
      auto &settex = ctx.encodeRenderCommand<wmtcmd_render_settexture>();
      settex.type = WMTRenderCommandSetFragmentTexture;
      settex.texture = view.texture;
      settex.index = uint8_t(i);
    }
    for (uint32_t i = 0; i < kD3D9VSSamplers; i++) {
      if (!vertex_textures[i].texture.ptr())
        continue;
      auto &view = ctx.access<PipelineStage::Vertex>(
          vertex_textures[i].texture, vertex_textures[i].view, ResourceAccess::Read
      );
      auto &settex = ctx.encodeRenderCommand<wmtcmd_render_settexture>();
      settex.type = WMTRenderCommandSetVertexTexture;
      settex.texture = view.texture;
      settex.index = uint8_t(i);
    }

    ctx.bumpVisibilityResultOffset(true);
    if (indexed) {
      WMT::Buffer index_buffer = index.staging;
      uint64_t index_offset = index.offset;
      if (index.buffer.ptr()) {
        auto [allocation, sub_offset] = ctx.access<PipelineStage::Vertex>(
            index.buffer, unsigned(index.offset), index.length, ResourceAccess::Read
        );
        index_buffer = allocation->buffer();
        index_offset += sub_offset;
      }
      auto &draw = ctx.encodeRenderCommand<wmtcmd_render_draw_indexed>();
      draw.type = WMTRenderCommandDrawIndexed;
      draw.primitive_type = draw_type;
      draw.index_type = index.type;
      draw.index_count = draw_count;
      draw.index_buffer = index_buffer;
      draw.index_buffer_offset = index_offset;
      draw.instance_count = 1;
      draw.base_vertex = base_vertex;
      draw.base_instance = 0;
    } else {
      auto &draw = ctx.encodeRenderCommand<wmtcmd_render_draw>();
      draw.type = WMTRenderCommandDraw;
      draw.primitive_type = draw_type;
      draw.vertex_start = start_vertex;
      draw.vertex_count = draw_count;
      draw.base_instance = 0;
      draw.instance_count = 1;
    }
  });
  return D3D_OK;
}

void
D3D9Renderer::fillRects(
    const D3D9State *state, const D3D9DrawTargets &targets, const std::vector<RECT> &rects, DWORD flags,
    D3DCOLOR color, float z, DWORD stencil
) {
  if (rects.empty())
    return;
  bool srgb_write = (flags & D3DCLEAR_TARGET) && srgbWrite(state, targets);
  auto output = outputKey(nullptr, targets, flags & D3DCLEAR_TARGET, srgb_write);
  auto pso = pipelines_.clear(output);
  if (!pso)
    return;

  WMTDepthStencilInfo ds;
  std::memset(&ds, 0, sizeof(ds));
  ds.depth_compare_function = WMTCompareFunctionAlways;
  ds.depth_write_enabled = (flags & D3DCLEAR_ZBUFFER) && output.depth_format != WMTPixelFormatInvalid;
  if ((flags & D3DCLEAR_STENCIL) && output.stencil_format != WMTPixelFormatInvalid) {
    ds.front_stencil = {true, WMTStencilOperationReplace, WMTStencilOperationReplace, WMTStencilOperationReplace,
                        WMTCompareFunctionAlways, 0xff, 0xff};
    ds.back_stencil = ds.front_stencil;
  }
  WMT::DepthStencilState dsso = pipelines_.depthStencil(ds);

  auto *sized = targets.color ? targets.color : targets.depth;
  uint32_t width = sized->width(), height = sized->height();
  std::vector<float> data(8 + rects.size() * 4);
  ColorToFloat4(color, data.data());
  if (targets.color && D3D9FormatHasNoAlpha(targets.color->image()->desc().format))
    data[3] = 1.0f;
  data[4] = z;
  for (size_t i = 0; i < rects.size(); i++) {
    auto &r = rects[i];
    data[8 + i * 4 + 0] = float(r.left) / width * 2.0f - 1.0f;
    data[8 + i * 4 + 1] = 1.0f - float(r.top) / height * 2.0f;
    data[8 + i * 4 + 2] = float(r.right) / width * 2.0f - 1.0f;
    data[8 + i * 4 + 3] = 1.0f - float(r.bottom) / height * 2.0f;
  }
  auto &stream = device_->stream();
  auto [buffer, offset] = stream.stage(data.data(), data.size() * sizeof(float), 256);

  beginPass(targets, srgb_write);
  stream.emit([pso = WMT::Reference<WMT::RenderPipelineState>(pso),
               dsso = WMT::Reference<WMT::DepthStencilState>(dsso), stencil = uint8_t(stencil), buffer, offset,
               width, height, count = uint32_t(rects.size())](ArgumentEncodingContext &ctx) {
    auto &setpso = ctx.encodeRenderCommand<wmtcmd_render_setpso>();
    setpso.type = WMTRenderCommandSetPSO;
    setpso.pso = pso;
    auto &setds = ctx.encodeRenderCommand<wmtcmd_render_setdepthstencilstate>();
    setds.type = WMTRenderCommandSetDepthStencilState;
    setds.depth_stencil_state = dsso;
    auto &setref = ctx.encodeRenderCommand<wmtcmd_render_setstencilref>();
    setref.type = WMTRenderCommandSetStencilRef;
    setref.stencil_ref = stencil;
    auto &setrs = ctx.encodeRenderCommand<wmtcmd_render_setrasterizerstate>();
    setrs.type = WMTRenderCommandSetRasterizerState;
    setrs.fill_mode = WMTTriangleFillModeFill;
    setrs.cull_mode = WMTCullModeNone;
    setrs.depth_clip_mode = WMTDepthClipModeClamp;
    setrs.winding = WMTWindingClockwise;
    setrs.depth_bias = 0;
    setrs.scole_scale = 0;
    setrs.depth_bias_clamp = 0;
    auto &setvp = ctx.encodeRenderCommand<wmtcmd_render_setviewport>();
    setvp.type = WMTRenderCommandSetViewport;
    setvp.viewport = {0, 0, double(width), double(height), 0, 1};
    auto &setsc = ctx.encodeRenderCommand<wmtcmd_render_setscissorrect>();
    setsc.type = WMTRenderCommandSetScissorRect;
    setsc.scissor_rect = {0, 0, width, height};
    for (auto type : {WMTRenderCommandSetVertexBuffer, WMTRenderCommandSetFragmentBuffer}) {
      auto &setc = ctx.encodeRenderCommand<wmtcmd_render_setbuffer>();
      setc.type = type;
      setc.buffer = buffer;
      setc.offset = offset;
      setc.index = 0;
    }
    // not the app's own draw: no query counts it
    ctx.bumpVisibilityResultOffset(false);
    auto &draw = ctx.encodeRenderCommand<wmtcmd_render_draw>();
    draw.type = WMTRenderCommandDraw;
    draw.primitive_type = WMTPrimitiveTypeTriangle;
    draw.vertex_start = 0;
    draw.vertex_count = count * 6;
    draw.base_instance = 0;
    draw.instance_count = 1;
  });
}

HRESULT
D3D9Renderer::blit(MTLD3D9Surface *src, const RECT &src_rect, MTLD3D9Surface *dst, const RECT &dst_rect, bool linear) {
  D3D9DrawTargets targets = {dst, nullptr};
  auto output = outputKey(nullptr, targets, true, false);
  auto pso = pipelines_.blit(output, linear);
  if (!pso)
    return D3DERR_DRIVERINTERNALERROR;
  WMTDepthStencilInfo ds;
  std::memset(&ds, 0, sizeof(ds));
  ds.depth_compare_function = WMTCompareFunctionAlways;
  WMT::DepthStencilState dsso = pipelines_.depthStencil(ds);

  float sw = float(src->width()), sh = float(src->height());
  float dw = float(dst->width()), dh = float(dst->height());
  float data[8] = {
      float(dst_rect.left) / dw * 2.0f - 1.0f, 1.0f - float(dst_rect.top) / dh * 2.0f,
      float(dst_rect.right) / dw * 2.0f - 1.0f, 1.0f - float(dst_rect.bottom) / dh * 2.0f,
      float(src_rect.left) / sw, float(src_rect.top) / sh, float(src_rect.right) / sw, float(src_rect.bottom) / sh,
  };
  auto &stream = device_->stream();
  auto [buffer, offset] = stream.stage(data, sizeof(data), 256);

  beginPass(targets, false);
  stream.emit([pso = WMT::Reference<WMT::RenderPipelineState>(pso),
               dsso = WMT::Reference<WMT::DepthStencilState>(dsso), buffer, offset, texture = src->texture(),
               view = src->view(), width = dst->width(), height = dst->height()](ArgumentEncodingContext &ctx) {
    auto &setpso = ctx.encodeRenderCommand<wmtcmd_render_setpso>();
    setpso.type = WMTRenderCommandSetPSO;
    setpso.pso = pso;
    auto &setds = ctx.encodeRenderCommand<wmtcmd_render_setdepthstencilstate>();
    setds.type = WMTRenderCommandSetDepthStencilState;
    setds.depth_stencil_state = dsso;
    auto &setrs = ctx.encodeRenderCommand<wmtcmd_render_setrasterizerstate>();
    setrs.type = WMTRenderCommandSetRasterizerState;
    setrs.fill_mode = WMTTriangleFillModeFill;
    setrs.cull_mode = WMTCullModeNone;
    setrs.depth_clip_mode = WMTDepthClipModeClip;
    setrs.winding = WMTWindingClockwise;
    setrs.depth_bias = 0;
    setrs.scole_scale = 0;
    setrs.depth_bias_clamp = 0;
    auto &setvp = ctx.encodeRenderCommand<wmtcmd_render_setviewport>();
    setvp.type = WMTRenderCommandSetViewport;
    setvp.viewport = {0, 0, double(width), double(height), 0, 1};
    auto &setsc = ctx.encodeRenderCommand<wmtcmd_render_setscissorrect>();
    setsc.type = WMTRenderCommandSetScissorRect;
    setsc.scissor_rect = {0, 0, width, height};
    auto &setc = ctx.encodeRenderCommand<wmtcmd_render_setbuffer>();
    setc.type = WMTRenderCommandSetVertexBuffer;
    setc.buffer = buffer;
    setc.offset = offset;
    setc.index = 0;
    auto &tex = ctx.access<PipelineStage::Pixel>(texture, view, ResourceAccess::Read);
    auto &settex = ctx.encodeRenderCommand<wmtcmd_render_settexture>();
    settex.type = WMTRenderCommandSetFragmentTexture;
    settex.texture = tex.texture;
    settex.index = 0;
    // not the app's own draw: no query counts it
    ctx.bumpVisibilityResultOffset(false);
    auto &draw = ctx.encodeRenderCommand<wmtcmd_render_draw>();
    draw.type = WMTRenderCommandDraw;
    draw.primitive_type = WMTPrimitiveTypeTriangle;
    draw.vertex_start = 0;
    draw.vertex_count = 6;
    draw.base_instance = 0;
    draw.instance_count = 1;
  });
  return D3D_OK;
}

} // namespace dxmt

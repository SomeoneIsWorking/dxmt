#include "d3d9_ff_shader.hpp"
#include <string_view>

namespace dxmt {

size_t
D3D9FFKeyHash::operator()(const D3D9FFKey &key) const {
  // FNV-1a over the bytes
  auto bytes = reinterpret_cast<const uint8_t *>(&key);
  uint64_t hash = 0xcbf29ce484222325ull;
  for (size_t i = 0; i < sizeof(key); i++) {
    hash ^= bytes[i];
    hash *= 0x100000001b3ull;
  }
  return size_t(hash);
}

namespace {

constexpr std::string_view kPrelude = R"(#include <metal_stdlib>
using namespace metal;

struct Light {
  float4 diffuse;
  float4 specular;
  float4 ambient;
  float4 position;
  float4 direction;
  float4 range_falloff_att0_att1;
  float4 att2_cos_theta_cos_phi;
};

struct Constants {
  float4x4 world;
  float4x4 world_view;
  float4x4 projection;
  float4x4 normal;
  float4x4 texture[8];
  float4 viewport;
  float4 depth_range;
  float4 material_diffuse;
  float4 material_ambient;
  float4 material_specular;
  float4 material_emissive;
  float4 material_power;
  float4 ambient;
  Light lights[8];
  float4 fog_color;
  float4 fog_params;
  float4 texture_factor;
  float4 stage_constants[8];
  float4 alpha_ref;
  float4 clip_planes[6];
  float4 point_size;
  float4 lod_bias[8];
  uint strides[16];
};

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

static float fog_factor(uint mode, float d, constant Constants &c) {
  if (mode == 3)
    return saturate((c.fog_params.y - d) / (c.fog_params.y - c.fog_params.x));
  if (mode == 1)
    return saturate(exp(-d * c.fog_params.z));
  float e = d * c.fog_params.z;
  return saturate(exp(-e * e));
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

std::string
Num(uint32_t v) {
  return std::to_string(v);
}

// "fetch_x(stream_s + vid * c.strides[s] + offset)", or `fallback` when the input is absent.
std::string
Fetch(const D3D9FFInput &input, const char *fallback) {
  auto fn = FetchFunction(input.type);
  if (!fn)
    return fallback;
  return std::string(fn) + "(stream" + Num(input.stream) + " + vid * c.strides[" + Num(input.stream) + "] + " +
         Num(input.offset) + ")";
}

bool
StageSamples(const D3D9FFStage &stage) {
  return stage.texture != D3D9FFTexture::None;
}

// The vertex output, and the fragment input without the vertex-only members.
void
WriteInterface(std::string &s, const D3D9FFKey &key, bool vertex) {
  const char *flat = key.flat_shading ? " [[flat]]" : "";
  s += vertex ? "struct VOut {\n" : "struct FIn {\n";
  s += "  float4 position [[position]];\n";
  s += std::string("  float4 diffuse [[user(diffuse)]]") + flat + ";\n";
  s += std::string("  float4 specular [[user(specular)]]") + flat + ";\n";
  for (uint32_t i = 0; i < key.stage_count; i++) {
    if (StageSamples(key.stages[i]))
      s += "  float4 tc" + Num(i) + " [[user(tc" + Num(i) + ")]];\n";
  }
  s += "  float fog [[user(fog)]];\n";
  if (vertex && key.points)
    s += "  float point_size [[point_size]];\n";
  if (vertex && key.clip_planes)
    s += "  float clip [[clip_distance]] [" + Num(kD3D9FFClipPlaneCount) + "];\n";
  s += "};\n\n";
}

// The source of a material color: D3DMCS_COLOR1 and COLOR2 read the vertex colors when they
// are present and D3DRS_COLORVERTEX is on.
std::string
MaterialSource(const D3D9FFKey &key, uint8_t source, const char *material) {
  if (key.color_vertex && source == D3DMCS_COLOR1 && key.color[0].type != D3DDECLTYPE_UNUSED)
    return "color0";
  if (key.color_vertex && source == D3DMCS_COLOR2 && key.color[1].type != D3DDECLTYPE_UNUSED)
    return "color1";
  return std::string("c.") + material;
}

void
WriteVertexShader(std::string &s, const D3D9FFKey &key) {
  s += "vertex VOut d3d9_ff_vs(uint vid [[vertex_id]], constant Constants &c [[buffer(" +
       Num(kD3D9FFConstantsSlot) + ")]]";
  uint32_t streams = 0;
  auto use = [&](const D3D9FFInput &input) {
    if (input.type != D3DDECLTYPE_UNUSED)
      streams |= 1u << input.stream;
  };
  use(key.position);
  use(key.normal);
  use(key.color[0]);
  use(key.color[1]);
  use(key.psize);
  for (auto &tc : key.texcoord)
    use(tc);
  for (uint32_t i = 0; i < 16; i++) {
    if (streams & (1u << i))
      s += ", device const uchar *stream" + Num(i) + " [[buffer(" + Num(i) + ")]]";
  }
  s += ") {\n  VOut out;\n";

  s += "  float4 pos = " + Fetch(key.position, "float4(0, 0, 0, 1)") + ";\n";
  s += "  float4 color0 = " + Fetch(key.color[0], "float4(1)") + ";\n";
  s += "  float4 color1 = " + Fetch(key.color[1], "float4(0)") + ";\n";
  s += "  float3 vpos = float3(0);\n  float3 normal = float3(0);\n";

  if (key.pretransformed) {
    // Screen-space position: undo the viewport so the rasterizer puts it back where it was.
    // D3D9 pixel centers sit on integer coordinates, Metal's on half-integers.
    s += R"(  float rhw = pos.w;
  float w = (rhw == 0.0 || isinf(rhw)) ? 1.0 : 1.0 / rhw;
  float2 ndc = float2((pos.x + 0.5 - c.viewport.x) / c.viewport.z * 2.0 - 1.0,
                      1.0 - (pos.y + 0.5 - c.viewport.y) / c.viewport.w * 2.0);
  float zr = c.depth_range.y - c.depth_range.x;
  float z = zr != 0.0 ? (pos.z - c.depth_range.x) / zr : 0.0;
  out.position = float4(ndc * w, z * w, w);
  out.diffuse = color0;
  out.specular = color1;
  out.fog = )";
    s += key.fog_table_mode != D3DFOG_NONE ? "pos.z;\n" : "color1.a;\n";
  } else {
    s += R"(  float4 wpos = c.world * pos;
  float4 view = c.world_view * pos;
  vpos = view.xyz / (view.w != 0.0 ? view.w : 1.0);
  float4 clip = c.projection * view;
  clip.xy += float2(1.0 / c.viewport.z, -1.0 / c.viewport.w) * clip.w;
  out.position = clip;
)";
    s += "  normal = (c.normal * float4(" + Fetch(key.normal, "float4(0)") + ".xyz, 0)).xyz;\n";
    if (key.normalize_normals)
      s += "  normal = length(normal) > 0.0 ? normalize(normal) : normal;\n";

    if (key.lighting) {
      s += "  float4 mat_diffuse = " + MaterialSource(key, key.diffuse_source, "material_diffuse") + ";\n";
      s += "  float4 mat_ambient = " + MaterialSource(key, key.ambient_source, "material_ambient") + ";\n";
      s += "  float4 mat_specular = " + MaterialSource(key, key.specular_source, "material_specular") + ";\n";
      s += "  float4 mat_emissive = " + MaterialSource(key, key.emissive_source, "material_emissive") + ";\n";
      s += "  float3 eye = ";
      s += key.local_viewer ? "length(vpos) > 0.0 ? -normalize(vpos) : float3(0, 0, -1);\n" : "float3(0, 0, -1);\n";
      s += "  float3 amb = float3(0), dif = float3(0), spec = float3(0);\n";
      for (uint32_t i = 0; i < key.light_count; i++) {
        std::string l = "c.lights[" + Num(i) + "]";
        s += "  {\n";
        if (key.light_types[i] == D3DLIGHT_DIRECTIONAL) {
          s += "    float3 L = -normalize(" + l + ".direction.xyz);\n    float att = 1.0;\n";
        } else {
          s += "    float3 Ld = " + l + ".position.xyz - vpos;\n    float d = length(Ld);\n";
          s += "    float3 L = d > 0.0 ? Ld / d : float3(0, 0, 1);\n";
          s += "    float4 ra = " + l + ".range_falloff_att0_att1;\n    float4 at = " + l + ".att2_cos_theta_cos_phi;\n";
          s += "    float att = d > ra.x ? 0.0 : 1.0 / max(ra.z + ra.w * d + at.x * d * d, 1e-6);\n";
          if (key.light_types[i] == D3DLIGHT_SPOT) {
            s += "    float rho = dot(-L, normalize(" + l + ".direction.xyz));\n";
            s += "    float spot = rho > at.y ? 1.0 : (rho <= at.z ? 0.0 : "
                 "pow(saturate((rho - at.z) / max(at.y - at.z, 1e-6)), ra.y));\n";
            s += "    att *= spot;\n";
          }
        }
        s += "    float ndotl = max(dot(normal, L), 0.0);\n";
        s += "    amb += " + l + ".ambient.rgb * att;\n";
        s += "    dif += " + l + ".diffuse.rgb * ndotl * att;\n";
        if (key.specular_enable) {
          s += "    if (ndotl > 0.0) {\n      float3 H = normalize(L + eye);\n";
          s += "      spec += " + l + ".specular.rgb * pow(max(dot(normal, H), 0.0), c.material_power.x) * att;\n    }\n";
        }
        s += "  }\n";
      }
      s += R"(  out.diffuse = float4(mat_emissive.rgb + mat_ambient.rgb * (c.ambient.rgb + amb) + mat_diffuse.rgb * dif,
                     mat_diffuse.a);
  out.specular = float4(mat_specular.rgb * spec, color1.a);
)";
    } else {
      s += "  out.diffuse = color0;\n  out.specular = color1;\n";
    }

    if (key.fog_table_mode != D3DFOG_NONE) {
      // Table fog runs per pixel on the depth: eye distance for a perspective projection.
      s += "  out.fog = c.projection[2][3] != 0.0 ? clip.w : clip.z / clip.w;\n";
    } else if (key.fog_vertex_mode != D3DFOG_NONE) {
      s += std::string("  out.fog = fog_factor(") + Num(key.fog_vertex_mode) + ", " +
           (key.range_fog ? "length(vpos)" : "abs(vpos.z)") + ", c);\n";
    } else {
      s += "  out.fog = color1.a;\n";
    }

    if (key.clip_planes) {
      for (uint32_t i = 0; i < kD3D9FFClipPlaneCount; i++) {
        if (key.clip_planes & (1u << i))
          s += "  out.clip[" + Num(i) + "] = dot(wpos, c.clip_planes[" + Num(i) + "]);\n";
        else
          s += "  out.clip[" + Num(i) + "] = 1.0;\n";
      }
    }
  }

  if (key.points)
    s += "  out.point_size = clamp(" +
         std::string(key.psize.type != D3DDECLTYPE_UNUSED ? Fetch(key.psize, "") + ".x" : "c.point_size.x") +
         ", max(c.point_size.y, 1.0), max(c.point_size.z, 1.0));\n";

  for (uint32_t i = 0; i < key.stage_count; i++) {
    auto &stage = key.stages[i];
    if (!StageSamples(stage))
      continue;
    std::string tc = "out.tc" + Num(i);
    uint32_t components = stage.coord_components;
    switch (stage.coord_gen << 16) {
    case D3DTSS_TCI_CAMERASPACENORMAL:
      s += "  " + tc + " = float4(normal, 1);\n";
      components = 3;
      break;
    case D3DTSS_TCI_CAMERASPACEPOSITION:
      s += "  " + tc + " = float4(vpos, 1);\n";
      components = 3;
      break;
    case D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR:
      s += "  { float3 e = length(vpos) > 0.0 ? normalize(vpos) : float3(0, 0, 1);\n";
      s += "    " + tc + " = float4(reflect(e, normal), 1); }\n";
      components = 3;
      break;
    case D3DTSS_TCI_SPHEREMAP:
      s += "  { float3 e = length(vpos) > 0.0 ? normalize(vpos) : float3(0, 0, 1);\n";
      s += "    float3 r = reflect(e, normal);\n";
      s += "    float m = 2.0 * sqrt(r.x * r.x + r.y * r.y + (r.z + 1.0) * (r.z + 1.0));\n";
      s += "    " + tc + " = float4(r.x / m + 0.5, r.y / m + 0.5, 0, 1); }\n";
      components = 2;
      break;
    default:
      s += "  " + tc + " = " + Fetch(key.texcoord[stage.coord_index & 7], "float4(0, 0, 0, 1)") + ";\n";
      break;
    }
    uint32_t count = stage.transform_flags & ~D3DTTFF_PROJECTED;
    if (count != D3DTTFF_DISABLE && !key.pretransformed) {
      // The component after the last one the input has reads 1, the rest 0, so a 2D
      // coordinate picks up the matrix's third row as its translation.
      if (components < 4) {
        s += "  " + tc + "[" + Num(components) + "] = 1.0;\n";
        for (uint32_t k = components + 1; k < 4; k++)
          s += "  " + tc + "[" + Num(k) + "] = 0.0;\n";
      }
      s += "  " + tc + " = c.texture[" + Num(i) + "] * " + tc + ";\n";
    }
  }
  s += "  return out;\n}\n\n";
}

const char *
FilterName(uint8_t filter) {
  return filter == D3DTEXF_POINT || filter == D3DTEXF_NONE ? "nearest" : "linear";
}

const char *
AddressName(uint8_t address) {
  switch (address) {
  case D3DTADDRESS_MIRROR:
  case D3DTADDRESS_MIRRORONCE:
    return "mirrored_repeat";
  case D3DTADDRESS_CLAMP:
    return "clamp_to_edge";
  case D3DTADDRESS_BORDER:
    return "clamp_to_border";
  default:
    return "repeat";
  }
}

void
WriteSampler(std::string &s, uint32_t i, const D3D9FFStage &stage) {
  static constexpr const char *kBorders[] = {"transparent_black", "opaque_black", "opaque_white"};
  s += "  constexpr sampler smp" + Num(i) + "(coord::normalized";
  s += std::string(", min_filter::") + FilterName(stage.min_filter);
  s += std::string(", mag_filter::") + FilterName(stage.mag_filter);
  s += std::string(", mip_filter::") +
       (stage.mip_filter == D3DTEXF_NONE ? "none" : stage.mip_filter == D3DTEXF_POINT ? "nearest" : "linear");
  s += std::string(", s_address::") + AddressName(stage.address[0]);
  s += std::string(", t_address::") + AddressName(stage.address[1]);
  s += std::string(", r_address::") + AddressName(stage.address[2]);
  s += std::string(", border_color::") + kBorders[stage.border < 3 ? stage.border : 1];
  if (stage.max_anisotropy > 1)
    s += ", max_anisotropy(" + Num(stage.max_anisotropy) + ")";
  if (stage.max_mip_level)
    s += ", lod_clamp(" + Num(stage.max_mip_level) + ".0, MAXFLOAT)";
  s += ");\n";
}

// The value of a D3DTA_* argument in stage `i`.
std::string
Arg(uint8_t arg, uint32_t i) {
  std::string v;
  switch (arg & D3DTA_SELECTMASK) {
  case D3DTA_DIFFUSE:
    v = "diffuse";
    break;
  case D3DTA_CURRENT:
    v = "current";
    break;
  case D3DTA_TEXTURE:
    v = "tex" + Num(i);
    break;
  case D3DTA_TFACTOR:
    v = "c.texture_factor";
    break;
  case D3DTA_SPECULAR:
    v = "specular";
    break;
  case D3DTA_TEMP:
    v = "temp";
    break;
  case D3DTA_CONSTANT:
    v = "c.stage_constants[" + Num(i) + "]";
    break;
  default:
    v = "current";
    break;
  }
  if (arg & D3DTA_ALPHAREPLICATE)
    v = "float4((" + v + ").a)";
  if (arg & D3DTA_COMPLEMENT)
    v = "(1.0 - " + v + ")";
  return v;
}

// One texture operation on float4 arguments a0, a1, a2.
std::string
Op(uint8_t op, uint32_t i) {
  switch (op) {
  case D3DTOP_SELECTARG1:
    return "a1";
  case D3DTOP_SELECTARG2:
    return "a2";
  case D3DTOP_MODULATE:
    return "a1 * a2";
  case D3DTOP_MODULATE2X:
    return "a1 * a2 * 2.0";
  case D3DTOP_MODULATE4X:
    return "a1 * a2 * 4.0";
  case D3DTOP_ADD:
    return "a1 + a2";
  case D3DTOP_ADDSIGNED:
    return "a1 + a2 - 0.5";
  case D3DTOP_ADDSIGNED2X:
    return "(a1 + a2 - 0.5) * 2.0";
  case D3DTOP_SUBTRACT:
    return "a1 - a2";
  case D3DTOP_ADDSMOOTH:
    return "a1 + a2 - a1 * a2";
  case D3DTOP_BLENDDIFFUSEALPHA:
    return "mix(a2, a1, diffuse.a)";
  case D3DTOP_BLENDTEXTUREALPHA:
    return "mix(a2, a1, tex" + Num(i) + ".a)";
  case D3DTOP_BLENDFACTORALPHA:
    return "mix(a2, a1, c.texture_factor.a)";
  case D3DTOP_BLENDTEXTUREALPHAPM:
    return "a1 + a2 * (1.0 - tex" + Num(i) + ".a)";
  case D3DTOP_BLENDCURRENTALPHA:
    return "mix(a2, a1, current.a)";
  case D3DTOP_MODULATEALPHA_ADDCOLOR:
    return "a1 + a1.a * a2";
  case D3DTOP_MODULATECOLOR_ADDALPHA:
    return "a1 * a2 + a1.a";
  case D3DTOP_MODULATEINVALPHA_ADDCOLOR:
    return "(1.0 - a1.a) * a2 + a1";
  case D3DTOP_MODULATEINVCOLOR_ADDALPHA:
    return "(1.0 - a1) * a2 + a1.a";
  case D3DTOP_DOTPRODUCT3:
    return "float4(saturate(dot(a1.rgb - 0.5, a2.rgb - 0.5) * 4.0))";
  case D3DTOP_MULTIPLYADD:
    return "a0 + a1 * a2";
  case D3DTOP_LERP:
    return "a0 * a1 + (1.0 - a0) * a2";
  default:
    // PREMODULATE and the bump-mapping ops aren't emulated: the stage passes its first
    // argument through.
    return "a1";
  }
}

const char *
CompareExpr(uint8_t func) {
  switch (func) {
  case D3DCMP_NEVER:
    return "false";
  case D3DCMP_LESS:
    return "a < r";
  case D3DCMP_EQUAL:
    return "a == r";
  case D3DCMP_LESSEQUAL:
    return "a <= r";
  case D3DCMP_GREATER:
    return "a > r";
  case D3DCMP_NOTEQUAL:
    return "a != r";
  case D3DCMP_GREATEREQUAL:
    return "a >= r";
  default:
    return "true";
  }
}

void
WritePixelShader(std::string &s, const D3D9FFKey &key) {
  s += "fragment float4 d3d9_ff_ps(FIn in [[stage_in]], constant Constants &c [[buffer(" +
       Num(kD3D9FFConstantsSlot) + ")]]";
  for (uint32_t i = 0; i < key.stage_count; i++) {
    auto &stage = key.stages[i];
    if (stage.texture == D3D9FFTexture::Tex2D)
      s += ", texture2d<float> t" + Num(i) + " [[texture(" + Num(i) + ")]]";
    else if (stage.texture == D3D9FFTexture::Cube)
      s += ", texturecube<float> t" + Num(i) + " [[texture(" + Num(i) + ")]]";
  }
  s += ") {\n";
  s += "  float4 diffuse = saturate(in.diffuse);\n  float4 specular = saturate(in.specular);\n";
  s += "  float4 current = diffuse;\n  float4 temp = float4(0);\n";

  for (uint32_t i = 0; i < key.stage_count; i++) {
    auto &stage = key.stages[i];
    s += "  {\n";
    if (StageSamples(stage)) {
      WriteSampler(s, i, stage);
      std::string tc = "in.tc" + Num(i);
      bool projected = stage.transform_flags & D3DTTFF_PROJECTED;
      uint32_t count = stage.transform_flags & ~D3DTTFF_PROJECTED;
      if (projected && count >= 2)
        tc = "(" + tc + " / " + tc + "[" + Num(count - 1) + "])";
      std::string coord = stage.texture == D3D9FFTexture::Cube ? tc + ".xyz" : tc + ".xy";
      s += "    float4 tex" + Num(i) + " = t" + Num(i) + ".sample(smp" + Num(i) + ", " + coord + ", bias(c.lod_bias[" +
           Num(i) + "].x));\n";
      if (stage.alpha_one)
        s += "    tex" + Num(i) + ".a = 1.0;\n";
    } else {
      s += "    float4 tex" + Num(i) + " = float4(1);\n";
    }
    auto args = [&](const uint8_t arg[3]) {
      s += "    a0 = " + Arg(arg[0], i) + ";\n    a1 = " + Arg(arg[1], i) + ";\n    a2 = " + Arg(arg[2], i) + ";\n";
    };
    s += "    float4 a0, a1, a2;\n";
    args(stage.color_arg);
    s += "    float4 color = " + Op(stage.color_op, i) + ";\n";
    if (stage.alpha_op == D3DTOP_DISABLE) {
      s += "    float alpha = current.a;\n";
    } else {
      args(stage.alpha_arg);
      s += "    float alpha = (" + Op(stage.alpha_op, i) + ").a;\n";
    }
    if (stage.color_op == D3DTOP_DOTPRODUCT3)
      s += "    alpha = color.a;\n";
    s += std::string("    ") + (stage.result_temp ? "temp" : "current") + " = saturate(float4(color.rgb, alpha));\n";
    s += "  }\n";
  }

  if (key.specular_enable)
    s += "  current.rgb = saturate(current.rgb + specular.rgb);\n";
  if (key.fog_enable) {
    if (key.fog_table_mode != D3DFOG_NONE)
      s += "  float f = fog_factor(" + Num(key.fog_table_mode) + ", in.fog, c);\n";
    else
      s += "  float f = saturate(in.fog);\n";
    s += "  current.rgb = mix(c.fog_color.rgb, current.rgb, f);\n";
  }
  if (key.alpha_func) {
    s += "  { float a = round(current.a * 255.0);\n    float r = c.alpha_ref.x;\n";
    s += std::string("    if (!(") + CompareExpr(key.alpha_func) + ")) discard_fragment(); }\n";
  }
  s += "  return current;\n}\n";
}

} // namespace

std::string
D3D9GenerateFFShader(const D3D9FFKey &key) {
  std::string s(kPrelude);
  s += "\n";
  WriteInterface(s, key, true);
  WriteInterface(s, key, false);
  WriteVertexShader(s, key);
  WritePixelShader(s, key);
  return s;
}

} // namespace dxmt

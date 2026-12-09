#include "d3d9_shader_msl.hpp"
#include "log/log.hpp"
#include <cstdio>
#include <cstring>
#include <map>

namespace dxmt {

namespace {

constexpr const char *kComp = "xyzw";
constexpr uint32_t kMaxTemps = 32;
constexpr uint32_t kVSOutputs = 12;
constexpr uint32_t kTexCoords = 8;
constexpr uint32_t kMaxCallDepth = 8;
// ps 1.x registers hold [-PixelShader1xMaxValue, PixelShader1xMaxValue]
constexpr const char *kPS1xMax = "8.0";

std::string
Num(int64_t v) {
  return std::to_string(v);
}

// The sampler type a `dcl` declares for a kind of texture, as the scan stores it.
uint8_t
DeclaredType(D3D9TextureKind kind) {
  switch (kind) {
  case D3D9TextureKind::Cube:
    return D3DSTT_CUBE >> D3DSP_TEXTURETYPE_SHIFT;
  case D3D9TextureKind::Volume:
    return D3DSTT_VOLUME >> D3DSP_TEXTURETYPE_SHIFT;
  default:
    return D3DSTT_2D >> D3DSP_TEXTURETYPE_SHIFT;
  }
}

std::string
Hex(uint32_t v) {
  char text[16];
  std::snprintf(text, sizeof(text), "0x%08xu", v);
  return text;
}

// The name a value links by between the stages; fog is a float, the rest float4.
std::string
LinkName(uint32_t usage, uint32_t index) {
  if (usage == D3DDECLUSAGE_COLOR && index < 2)
    return index ? "specular" : "diffuse";
  if (usage == D3DDECLUSAGE_TEXCOORD)
    return "tc" + Num(index);
  if (usage == D3DDECLUSAGE_FOG && index == 0)
    return "fog";
  return "u" + Num(usage) + "_" + Num(index);
}

bool
IsInterpolated(uint32_t usage) {
  return usage != D3DDECLUSAGE_POSITION && usage != D3DDECLUSAGE_POSITIONT && usage != D3DDECLUSAGE_PSIZE;
}

struct Decl {
  uint8_t usage;
  uint8_t index;
  uint8_t mask;
  bool centroid;
};

// What a shader declares and uses, gathered before writing it.
struct Scan {
  uint32_t temps = 0;
  bool const_relative = false;
  std::map<uint32_t, const uint32_t *> float_defs;
  std::map<uint32_t, const uint32_t *> int_defs;
  std::map<uint32_t, uint32_t> bool_defs;
  std::map<uint32_t, Decl> inputs;   // vs: v#; ps 3.0: v#; ps 2.x: v# colours
  std::map<uint32_t, Decl> texcoords; // ps 2.x: t#
  std::map<uint32_t, Decl> outputs;  // vs 3.0: o#
  uint8_t sampler_types[16] = {};    // D3DSTT_* >> 27, 0 when not declared
  std::map<uint32_t, size_t> labels; // label number to its instruction
  bool writes_depth = false;
  bool writes_point_size = false;
};

class Writer {
public:
  Writer(const D3D9ShaderProgram &p) : p_(p) {}

  bool
  scan() {
    for (size_t n = 0; n < p_.instructions.size(); n++) {
      auto &ins = p_.instructions[n];
      if (ins.has_dst)
        note(ins.dst.reg, ins.dst.relative);
      for (uint32_t i = 0; i < ins.src_count; i++)
        note(ins.src[i].reg, ins.src[i].relative);
      switch (ins.opcode) {
      case D3DSIO_DEF:
        s_.float_defs[ins.dst.reg.index] = ins.values;
        break;
      case D3DSIO_DEFI:
        s_.int_defs[ins.dst.reg.index] = ins.values;
        break;
      case D3DSIO_DEFB:
        s_.bool_defs[ins.dst.reg.index] = ins.values[0];
        break;
      case D3DSIO_LABEL:
        s_.labels[ins.src[0].reg.index] = n;
        break;
      case D3DSIO_DCL: {
        Decl d = {ins.usage, ins.usage_index, ins.dst.mask,
                  (ins.dst.modifiers & (D3DSPDM_MSAMPCENTROID >> D3DSP_DSTMOD_SHIFT)) != 0};
        auto &r = ins.dst.reg;
        if (r.type == D3DSPR_SAMPLER && r.index < 16)
          s_.sampler_types[r.index] = ins.texture_type;
        else if (r.type == D3DSPR_INPUT)
          s_.inputs[r.index] = d;
        else if (r.type == D3DSPR_TEXTURE)
          s_.texcoords[r.index] = d;
        else if (r.type == D3DSPR_OUTPUT)
          s_.outputs[r.index] = d;
        break;
      }
      default:
        break;
      }
      if (ins.has_dst && ins.dst.reg.type == D3DSPR_DEPTHOUT)
        s_.writes_depth = true;
      if (ins.opcode == D3DSIO_TEXM3x2DEPTH || ins.opcode == D3DSIO_TEXDEPTH)
        s_.writes_depth = true;
      if (ins.has_dst && ins.dst.reg.type == D3DSPR_RASTOUT && ins.dst.reg.index == D3DSRO_POINT_SIZE)
        s_.writes_point_size = true;
    }
    for (auto &[reg, d] : s_.outputs)
      if (d.usage == D3DDECLUSAGE_PSIZE)
        s_.writes_point_size = true;
    return ok_;
  }

  const Scan &
  info() const {
    return s_;
  }

  // The body: main, with subroutines inlined at their calls.
  bool
  writeBody(std::string &out) {
    body_ = &out;
    indent_ = 1;
    for (size_t n = 0; n < p_.instructions.size() && ok_; n++) {
      auto &ins = p_.instructions[n];
      if (ins.opcode == D3DSIO_LABEL)
        break;
      if (ins.opcode == D3DSIO_RET && depth_ == 0)
        break;
      instruction(ins);
    }
    if (depth_ != 0)
      fail("unbalanced control flow");
    return ok_;
  }

  // Locals every shader declares, and the constants its def instructions give.
  std::string
  locals(const char *float_count) const {
    std::string s;
    for (uint32_t i = 0; i < s_.temps; i++)
      s += "  float4 r" + Num(i) + " = float4(0);\n";
    s += "  int4 a0 = int4(0);\n  int aL = 0;\n  bool4 p0 = bool4(false);\n";
    for (auto &[i, v] : s_.float_defs)
      s += "  const float4 cd" + Num(i) + " = as_type<float4>(uint4(" + Hex(v[0]) + ", " + Hex(v[1]) + ", " +
           Hex(v[2]) + ", " + Hex(v[3]) + "));\n";
    if (s_.const_relative) {
      s += std::string("  float4 cr[") + float_count + "];\n";
      s += std::string("  for (uint i = 0; i < ") + float_count + "; i++)\n    cr[i] = k.f[i];\n";
      for (auto &[i, v] : s_.float_defs)
        s += "  cr[" + Num(i) + "] = cd" + Num(i) + ";\n";
    }
    return s;
  }

  bool
  failed() const {
    return !ok_;
  }
  const std::string &
  reason() const {
    return reason_;
  }

  void
  fail(const std::string &why) {
    if (ok_)
      reason_ = why;
    ok_ = false;
  }

  // set by the stage writers
  const D3D9PSKey *ps_key = nullptr;
  const D3D9VSKey *vs_key = nullptr;
  bool sampler_used[16] = {};

private:
  void
  note(const D3D9ShaderRegister &r, const D3D9ShaderRelative &rel) {
    if (r.type == D3DSPR_TEMP) {
      if (r.index >= kMaxTemps)
        fail("temporary r" + Num(r.index));
      else
        s_.temps = std::max<uint32_t>(s_.temps, r.index + 1);
    }
    if (rel.present && (r.type == D3DSPR_CONST || r.type == D3DSPR_CONST2 || r.type == D3DSPR_CONST3 ||
                        r.type == D3DSPR_CONST4))
      s_.const_relative = true;
  }

  void
  line(const std::string &text) {
    body_->append(size_t(indent_) * 2, ' ');
    *body_ += text;
    *body_ += '\n';
  }

  std::string
  relative(const D3D9ShaderRelative &rel) {
    if (rel.reg.type == D3DSPR_LOOP)
      return "aL";
    if (rel.reg.type == D3DSPR_ADDR)
      return std::string("a0.") + kComp[rel.component];
    fail("relative addressing through register type " + Num(rel.reg.type));
    return "0";
  }

  std::string
  floatConst(uint32_t index, const D3D9ShaderRelative &rel) {
    if (rel.present) {
      uint32_t count = p_.pixel ? kD3D9PSFloatConstants : kD3D9VSFloatConstants;
      return "cr[clamp(" + relative(rel) + " + " + Num(index) + ", 0, " + Num(count - 1) + ")]";
    }
    if (s_.float_defs.count(index))
      return "cd" + Num(index);
    return "k.f[" + Num(index) + "]";
  }

public:
  std::string
  intConst(uint32_t index) const {
    auto it = s_.int_defs.find(index);
    if (it != s_.int_defs.end())
      return "int4(" + Num(int32_t(it->second[0])) + ", " + Num(int32_t(it->second[1])) + ", " +
             Num(int32_t(it->second[2])) + ", " + Num(int32_t(it->second[3])) + ")";
    return "k.i[" + Num(index) + "]";
  }

  std::string
  boolConst(uint32_t index) const {
    auto it = s_.bool_defs.find(index);
    if (it != s_.bool_defs.end())
      return it->second ? "true" : "false";
    return "(k.b[" + Num(index) + "] != 0)";
  }

private:
  // A register's value as a float4, before swizzle and modifier.
  std::string
  value(const D3D9ShaderRegister &r, const D3D9ShaderRelative &rel) {
    switch (r.type) {
    case D3DSPR_TEMP:
      return "r" + Num(r.index);
    case D3DSPR_INPUT:
      return "v" + Num(r.index);
    case D3DSPR_CONST:
      return floatConst(r.index, rel);
    case D3DSPR_CONST2:
      return floatConst(r.index + 2048, rel);
    case D3DSPR_CONST3:
      return floatConst(r.index + 4096, rel);
    case D3DSPR_CONST4:
      return floatConst(r.index + 6144, rel);
    case D3DSPR_ADDR: // D3DSPR_TEXTURE in a pixel shader
      return p_.pixel ? "t" + Num(r.index) : "float4(a0)";
    case D3DSPR_CONSTINT:
      return "float4(" + intConst(r.index) + ")";
    case D3DSPR_CONSTBOOL:
      return "float4(" + boolConst(r.index) + " ? 1.0 : 0.0)";
    case D3DSPR_LOOP:
      return "float4(float(aL))";
    case D3DSPR_PREDICATE:
      return "float4(p0)";
    case D3DSPR_MISCTYPE:
      return r.index == D3DSMO_POSITION ? "vpos" : "vface";
    case D3DSPR_COLOROUT:
      return "oC" + Num(r.index);
    case D3DSPR_RASTOUT:
    case D3DSPR_ATTROUT:
    case D3DSPR_TEXCRDOUT:
      return dstName(r);
    default:
      fail("source register type " + Num(r.type));
      return "float4(0)";
    }
  }

  std::string
  swizzled(const D3D9ShaderSrc &src) {
    std::string v = value(src.reg, src.relative);
    if (src.swizzle[0] == 0 && src.swizzle[1] == 1 && src.swizzle[2] == 2 && src.swizzle[3] == 3)
      return v;
    std::string sw = ".";
    for (uint32_t c = 0; c < 4; c++)
      sw += kComp[src.swizzle[c]];
    return v + sw;
  }

public:
  // A source operand: register, swizzle and modifier, as a float4.
  std::string
  src(const D3D9ShaderSrc &s) {
    std::string v = swizzled(s);
    switch (s.modifier) {
    case D3DSPSM_NONE >> D3DSP_SRCMOD_SHIFT:
      return v;
    case D3DSPSM_NEG >> D3DSP_SRCMOD_SHIFT:
      return "(-" + v + ")";
    case D3DSPSM_BIAS >> D3DSP_SRCMOD_SHIFT:
      return "(" + v + " - 0.5)";
    case D3DSPSM_BIASNEG >> D3DSP_SRCMOD_SHIFT:
      return "(0.5 - " + v + ")";
    case D3DSPSM_SIGN >> D3DSP_SRCMOD_SHIFT:
      return "(2.0 * " + v + " - 1.0)";
    case D3DSPSM_SIGNNEG >> D3DSP_SRCMOD_SHIFT:
      return "(1.0 - 2.0 * " + v + ")";
    case D3DSPSM_COMP >> D3DSP_SRCMOD_SHIFT:
      return "(1.0 - " + v + ")";
    case D3DSPSM_X2 >> D3DSP_SRCMOD_SHIFT:
      return "(2.0 * " + v + ")";
    case D3DSPSM_X2NEG >> D3DSP_SRCMOD_SHIFT:
      return "(-2.0 * " + v + ")";
    case D3DSPSM_DZ >> D3DSP_SRCMOD_SHIFT:
      return "d3d9_divide(" + v + ", (" + v + ").z)";
    case D3DSPSM_DW >> D3DSP_SRCMOD_SHIFT:
      return "d3d9_divide(" + v + ", (" + v + ").w)";
    case D3DSPSM_ABS >> D3DSP_SRCMOD_SHIFT:
      return "abs(" + v + ")";
    case D3DSPSM_ABSNEG >> D3DSP_SRCMOD_SHIFT:
      return "(-abs(" + v + "))";
    default:
      fail("source modifier " + Num(s.modifier));
      return v;
    }
  }

  // One component of a source: its replicate swizzle, or w without one.
  std::string
  scalar(const D3D9ShaderSrc &s) {
    return "(" + src(s) + ").w";
  }

  std::string
  dstName(const D3D9ShaderRegister &r) {
    switch (r.type) {
    case D3DSPR_TEMP:
      return "r" + Num(r.index);
    case D3DSPR_ADDR:
      return p_.pixel ? "t" + Num(r.index) : "a0";
    case D3DSPR_RASTOUT:
      return r.index == D3DSRO_POSITION ? "oPos" : r.index == D3DSRO_FOG ? "oFog" : "oPts";
    case D3DSPR_ATTROUT:
      return "oD" + Num(r.index);
    case D3DSPR_TEXCRDOUT: // D3DSPR_OUTPUT in vs 3.0
      return (p_.major >= 3 ? "o" : "oT") + Num(r.index);
    case D3DSPR_COLOROUT:
      return "oC" + Num(r.index);
    case D3DSPR_DEPTHOUT:
      return "oDepth";
    case D3DSPR_PREDICATE:
      return "p0";
    default:
      fail("destination register type " + Num(r.type));
      return "r0";
    }
  }

  // Writes `v` (a float4) to the destination with its mask, modifiers and predicate.
  void
  write(const D3D9ShaderInstruction &ins, std::string v, uint8_t allowed = 0xf) {
    auto &d = ins.dst;
    uint8_t mask = d.mask & allowed;
    if (!mask)
      return;
    if (d.relative.present) {
      fail("relative destination");
      return;
    }
    if (d.shift > 0)
      v = "(" + v + " * " + Num(1 << d.shift) + ".0)";
    else if (d.shift < 0)
      v = "(" + v + " / " + Num(1 << -d.shift) + ".0)";
    if (d.modifiers & (D3DSPDM_SATURATE >> D3DSP_DSTMOD_SHIFT))
      v = "saturate(" + v + ")";
    if (p_.pixel && p_.major == 1)
      v = std::string("clamp(") + v + ", -" + kPS1xMax + ", " + kPS1xMax + ")";

    std::string name = dstName(d.reg);
    std::string m;
    for (uint32_t c = 0; c < 4; c++)
      if (mask & (1u << c))
        m += kComp[c];
    bool address = !p_.pixel && d.reg.type == D3DSPR_ADDR;
    if (address) {
      // mova rounds; vs 1.1's mov to a0 floors
      v = ins.opcode == D3DSIO_MOVA ? "int4(rint(" + v + "))" : "int4(floor(" + v + "))";
    }
    std::string value = "(" + v + ")." + m;
    if (ins.predicated) {
      std::string pred;
      bool neg = ins.predicate.modifier == (D3DSPSM_NOT >> D3DSP_SRCMOD_SHIFT);
      for (uint32_t c = 0; c < 4; c++) {
        if (!(mask & (1u << c)))
          continue;
        pred += pred.empty() ? "" : ", ";
        pred += std::string(neg ? "!" : "") + "p0." + kComp[ins.predicate.swizzle[c]];
      }
      std::string type = m.size() == 1 ? "bool" : "bool" + Num(m.size());
      value = "select(" + name + "." + m + ", " + value + ", " + type + "(" + pred + "))";
    }
    line(name + "." + m + " = " + value + ";");
  }

  void
  writeBool(const D3D9ShaderInstruction &ins, const std::string &v) {
    std::string m;
    for (uint32_t c = 0; c < 4; c++)
      if (ins.dst.mask & (1u << c))
        m += kComp[c];
    line("p0." + m + " = (" + v + ")." + m + ";");
  }

private:
  static const char *
  compare(uint8_t control) {
    switch (control) {
    case D3DSPC_GT:
      return ">";
    case D3DSPC_EQ:
      return "==";
    case D3DSPC_GE:
      return ">=";
    case D3DSPC_LT:
      return "<";
    case D3DSPC_NE:
      return "!=";
    case D3DSPC_LE:
      return "<=";
    default:
      return nullptr;
    }
  }

  std::string
  condition(const D3D9ShaderSrc &s) {
    bool neg = s.modifier == (D3DSPSM_NOT >> D3DSP_SRCMOD_SHIFT);
    std::string c;
    if (s.reg.type == D3DSPR_CONSTBOOL)
      c = boolConst(s.reg.index);
    else if (s.reg.type == D3DSPR_PREDICATE)
      c = std::string("p0.") + kComp[s.swizzle[0]];
    else
      fail("condition register type " + Num(s.reg.type));
    return neg ? "!" + c : c;
  }

  std::string
  comparison(const D3D9ShaderInstruction &ins) {
    auto op = compare(ins.control);
    if (!op) {
      fail("comparison " + Num(ins.control));
      return "false";
    }
    return "(" + src(ins.src[0]) + ").x " + op + " (" + src(ins.src[1]) + ").x";
  }

  // Rows `index`.. of a matrix operand.
  D3D9ShaderSrc
  row(const D3D9ShaderSrc &m, uint32_t i) {
    D3D9ShaderSrc r = m;
    r.reg.index = uint16_t(r.reg.index + i);
    return r;
  }

  void
  matrix(const D3D9ShaderInstruction &ins, uint32_t columns, uint32_t rows) {
    std::string a = src(ins.src[0]);
    std::string v = "float4(";
    for (uint32_t i = 0; i < 4; i++) {
      v += i ? ", " : "";
      if (i >= rows) {
        v += "0.0";
        continue;
      }
      std::string b = src(row(ins.src[1], i));
      v += columns == 4 ? "dot(" + a + ", " + b + ")" : "dot((" + a + ").xyz, (" + b + ").xyz)";
    }
    v += ")";
    write(ins, v, uint8_t((1u << rows) - 1));
  }

  void
  call(uint32_t label, const std::string &condition) {
    auto it = s_.labels.find(label);
    if (it == s_.labels.end()) {
      fail("call to a missing label");
      return;
    }
    if (calls_ >= kMaxCallDepth) {
      fail("calls nested too deep");
      return;
    }
    line(condition.empty() ? "do {" : "if (" + condition + ") do {");
    indent_++;
    calls_++;
    int saved_depth = depth_, saved_loops = loops_;
    depth_ = 0;
    loops_ = 0;
    for (size_t n = it->second + 1; n < p_.instructions.size() && ok_; n++) {
      auto &ins = p_.instructions[n];
      if (ins.opcode == D3DSIO_LABEL)
        break;
      if (ins.opcode == D3DSIO_RET && depth_ == 0)
        break;
      instruction(ins);
    }
    if (depth_ != 0)
      fail("unbalanced control flow in a subroutine");
    depth_ = saved_depth;
    loops_ = saved_loops;
    calls_--;
    indent_--;
    line("} while (false);");
  }

public:
  // The texture register a sample reads, with its coordinate as a float4 expression; `how` is
  // "", "bias", "level" or "grad" (then `ddx`, `ddy`).
  std::string
  sample(uint32_t n, const std::string &coord, const char *how = "", const std::string &ddx = "",
         const std::string &ddy = "") {
    if (n >= (p_.pixel ? kD3D9PSSamplers : kD3D9VSSamplers))
      return "float4(0, 0, 0, 1)";
    auto &sk = p_.pixel ? ps_key->samplers[n] : vs_key->samplers[n];
    uint8_t declared = s_.sampler_types[n];
    if (sk.texture == D3D9TextureKind::None)
      return "float4(0, 0, 0, 1)";
    // A sampler declared for another kind of texture than the one bound reads nothing.
    if (declared && declared != DeclaredType(sk.texture))
      return "float4(0, 0, 0, 1)";
    bool cube = sk.texture == D3D9TextureKind::Cube;
    bool volume = sk.texture == D3D9TextureKind::Volume;
    sampler_used[n] = true;
    std::string c = "(" + coord + ")" + (cube || volume ? ".xyz" : ".xy");
    std::string bias = "k.lod_bias[" + Num(n) + "].x";
    std::string option;
    // A vertex function has no derivatives: it samples a given level (texldl), else the top one.
    if (!p_.pixel)
      option = !std::strcmp(how, "level") ? ", level((" + coord + ").w)" : ", level(0)";
    else if (!std::strcmp(how, "bias"))
      option = ", bias(" + bias + " + (" + coord + ").w)";
    else if (!std::strcmp(how, "level"))
      option = ", level((" + coord + ").w)";
    else if (!std::strcmp(how, "grad"))
      option = cube     ? ", gradientcube((" + ddx + ").xyz, (" + ddy + ").xyz)"
               : volume ? ", gradient3d((" + ddx + ").xyz, (" + ddy + ").xyz)"
                        : ", gradient2d((" + ddx + ").xy, (" + ddy + ").xy)";
    else
      option = ", bias(" + bias + ")";
    std::string s = "t_" + Num(n) + ".sample(smp" + Num(n) + ", " + c + option + ")";
    if (sk.alpha_one)
      s = "float4((" + s + ").rgb, 1.0)";
    return s;
  }

private:
  // ps 1.x texture addressing: the stage's interpolated texture coordinate.
  std::string
  stageCoord(uint32_t n) {
    return "tc_in" + Num(n);
  }

  // The coordinate ps 1.0-1.3's tex samples stage `n` with, projected when the stage says so.
  std::string
  projectedCoord(uint32_t n) {
    uint8_t by = n < 8 ? ps_key->projected[n] : 0;
    std::string c = stageCoord(n);
    if (!by)
      return c;
    return "d3d9_divide(" + c + ", " + c + "." + kComp[by] + ")";
  }

  void
  instruction(const D3D9ShaderInstruction &ins) {
    auto S = [&](uint32_t i) { return src(ins.src[i]); };
    switch (ins.opcode) {
    case D3DSIO_NOP:
    case D3DSIO_DCL:
    case D3DSIO_DEF:
    case D3DSIO_DEFI:
    case D3DSIO_DEFB:
    case D3DSIO_PHASE:
      return;
    case D3DSIO_MOV:
    case D3DSIO_MOVA:
      write(ins, S(0));
      return;
    case D3DSIO_ADD:
      write(ins, S(0) + " + " + S(1));
      return;
    case D3DSIO_SUB:
      write(ins, S(0) + " - " + S(1));
      return;
    case D3DSIO_MUL:
      write(ins, S(0) + " * " + S(1));
      return;
    case D3DSIO_MAD:
      write(ins, S(0) + " * " + S(1) + " + " + S(2));
      return;
    case D3DSIO_LRP:
      write(ins, "mix(" + S(2) + ", " + S(1) + ", " + S(0) + ")");
      return;
    case D3DSIO_MIN:
      write(ins, "min(" + S(0) + ", " + S(1) + ")");
      return;
    case D3DSIO_MAX:
      write(ins, "max(" + S(0) + ", " + S(1) + ")");
      return;
    case D3DSIO_SLT:
      write(ins, "select(float4(0), float4(1), " + S(0) + " < " + S(1) + ")");
      return;
    case D3DSIO_SGE:
      write(ins, "select(float4(0), float4(1), " + S(0) + " >= " + S(1) + ")");
      return;
    case D3DSIO_DP3:
      write(ins, "float4(dot((" + S(0) + ").xyz, (" + S(1) + ").xyz))");
      return;
    case D3DSIO_DP4:
      write(ins, "float4(dot(" + S(0) + ", " + S(1) + "))");
      return;
    case D3DSIO_DP2ADD:
      write(ins, "float4(dot((" + S(0) + ").xy, (" + S(1) + ").xy) + " + scalar(ins.src[2]) + ")");
      return;
    case D3DSIO_RCP:
      write(ins, "float4(1.0 / " + scalar(ins.src[0]) + ")");
      return;
    case D3DSIO_RSQ:
      write(ins, "float4(rsqrt(abs(" + scalar(ins.src[0]) + ")))");
      return;
    case D3DSIO_EXP:
      write(ins, "float4(exp2(" + scalar(ins.src[0]) + "))");
      return;
    case D3DSIO_EXPP:
      if (!p_.pixel && p_.major == 1) {
        line("{ float e = " + scalar(ins.src[0]) + "; float f = floor(e);");
        write(ins, "float4(exp2(f), e - f, exp2(e), 1.0)");
        line("}");
      } else {
        write(ins, "float4(exp2(" + scalar(ins.src[0]) + "))");
      }
      return;
    case D3DSIO_LOG:
      write(ins, "float4(log2(abs(" + scalar(ins.src[0]) + ")))");
      return;
    case D3DSIO_LOGP:
      if (!p_.pixel && p_.major == 1) {
        line("{ float l = abs(" + scalar(ins.src[0]) + "); float e = floor(log2(l));");
        write(ins, "float4(e, l / exp2(e), log2(l), 1.0)");
        line("}");
      } else {
        write(ins, "float4(log2(abs(" + scalar(ins.src[0]) + ")))");
      }
      return;
    case D3DSIO_LIT:
      line("{ float4 l = " + S(0) + ";");
      write(ins, "float4(1.0, max(l.x, 0.0), l.x > 0.0 ? pow(max(l.y, 0.0), clamp(l.w, -128.0, 128.0)) : 0.0, 1.0)");
      line("}");
      return;
    case D3DSIO_DST:
      write(ins, "float4(1.0, (" + S(0) + ").y * (" + S(1) + ").y, (" + S(0) + ").z, (" + S(1) + ").w)");
      return;
    case D3DSIO_FRC:
      write(ins, "fract(" + S(0) + ")");
      return;
    case D3DSIO_POW:
      write(ins, "float4(pow(abs(" + scalar(ins.src[0]) + "), " + scalar(ins.src[1]) + "))");
      return;
    case D3DSIO_CRS:
      write(ins, "float4(cross((" + S(0) + ").xyz, (" + S(1) + ").xyz), 0.0)", 0x7);
      return;
    case D3DSIO_SGN:
      write(ins, "sign(" + S(0) + ")");
      return;
    case D3DSIO_ABS:
      write(ins, "abs(" + S(0) + ")");
      return;
    case D3DSIO_NRM:
      line("{ float4 n = " + S(0) + "; float l = dot(n.xyz, n.xyz);");
      write(ins, "n * (l > 0.0 ? rsqrt(l) : 0.0)");
      line("}");
      return;
    case D3DSIO_SINCOS:
      line("{ float a = " + scalar(ins.src[0]) + ";");
      write(ins, "float4(cos(a), sin(a), 0.0, 0.0)", 0x3);
      line("}");
      return;
    case D3DSIO_CMP:
      write(ins, "select(" + S(2) + ", " + S(1) + ", " + S(0) + " >= 0.0)");
      return;
    case D3DSIO_CND:
      if (p_.version() <= 0x103)
        write(ins, "(" + scalar(ins.src[0]) + " > 0.5 ? " + S(1) + " : " + S(2) + ")");
      else
        write(ins, "select(" + S(2) + ", " + S(1) + ", " + S(0) + " > 0.5)");
      return;
    case D3DSIO_DSX:
      write(ins, "dfdx(" + S(0) + ")");
      return;
    case D3DSIO_DSY:
      write(ins, "dfdy(" + S(0) + ")");
      return;
    case D3DSIO_M4x4:
      matrix(ins, 4, 4);
      return;
    case D3DSIO_M4x3:
      matrix(ins, 4, 3);
      return;
    case D3DSIO_M3x4:
      matrix(ins, 3, 4);
      return;
    case D3DSIO_M3x3:
      matrix(ins, 3, 3);
      return;
    case D3DSIO_M3x2:
      matrix(ins, 3, 2);
      return;
    case D3DSIO_SETP:
      writeBool(ins, S(0) + " " + (compare(ins.control) ? compare(ins.control) : "==") + " " + S(1));
      return;

    // control flow
    case D3DSIO_IF:
      line("if (" + condition(ins.src[0]) + ") {");
      indent_++;
      depth_++;
      return;
    case D3DSIO_IFC:
      line("if (" + comparison(ins) + ") {");
      indent_++;
      depth_++;
      return;
    case D3DSIO_ELSE:
      indent_--;
      line("} else {");
      indent_++;
      return;
    case D3DSIO_ENDIF:
      indent_--;
      depth_--;
      line("}");
      return;
    case D3DSIO_REP:
      line("for (int rep" + Num(loops_) + " = 0; rep" + Num(loops_) + " < min(" + intConst(ins.src[0].reg.index) +
           ".x, 255); rep" + Num(loops_) + "++) {");
      indent_++;
      depth_++;
      loops_++;
      return;
    case D3DSIO_ENDREP:
      indent_--;
      depth_--;
      loops_--;
      line("}");
      return;
    case D3DSIO_LOOP: {
      std::string l = "loop" + Num(loops_);
      line("{ int4 " + l + " = " + intConst(ins.src[1].reg.index) + "; int " + l + "_aL = aL; aL = " + l + ".y;");
      line("for (int " + l + "_i = 0; " + l + "_i < min(" + l + ".x, 255); " + l + "_i++, aL += " + l + ".z) {");
      indent_++;
      depth_++;
      loops_++;
      return;
    }
    case D3DSIO_ENDLOOP:
      indent_--;
      depth_--;
      loops_--;
      line("} aL = loop" + Num(loops_) + "_aL; }");
      return;
    case D3DSIO_BREAK:
      line("break;");
      return;
    case D3DSIO_BREAKC:
      line("if (" + comparison(ins) + ") break;");
      return;
    case D3DSIO_BREAKP:
      line("if (" + condition(ins.src[0]) + ") break;");
      return;
    case D3DSIO_CALL:
      call(ins.src[0].reg.index, "");
      return;
    case D3DSIO_CALLNZ:
      call(ins.src[0].reg.index, condition(ins.src[1]));
      return;
    case D3DSIO_RET:
      if (!calls_ || loops_)
        fail("return inside a loop or outside a subroutine");
      line("break;");
      return;

    // textures
    case D3DSIO_TEX:
      if (p_.major >= 2) {
        const char *how = ins.control == (D3DSI_TEXLD_PROJECT >> D3DSP_OPCODESPECIFICCONTROL_SHIFT) ? ""
                          : ins.control == (D3DSI_TEXLD_BIAS >> D3DSP_OPCODESPECIFICCONTROL_SHIFT)  ? "bias"
                                                                                                      : "";
        std::string coord = S(0);
        if (ins.control == (D3DSI_TEXLD_PROJECT >> D3DSP_OPCODESPECIFICCONTROL_SHIFT))
          coord = "d3d9_divide(" + coord + ", (" + coord + ").w)";
        write(ins, sample(ins.src[1].reg.index, coord, how));
      } else if (p_.version() == 0x104) {
        write(ins, sample(ins.dst.reg.index, S(0)));
      } else {
        write(ins, sample(ins.dst.reg.index, projectedCoord(ins.dst.reg.index)));
      }
      return;
    case D3DSIO_TEXLDL:
      write(ins, sample(ins.src[1].reg.index, S(0), "level"));
      return;
    case D3DSIO_TEXLDD:
      write(ins, sample(ins.src[1].reg.index, S(0), "grad", S(2), S(3)));
      return;
    case D3DSIO_TEXCOORD:
      if (p_.version() == 0x104)
        write(ins, S(0));
      else
        write(ins, "float4(saturate(" + stageCoord(ins.dst.reg.index) + ".xyz), 1.0)");
      return;
    case D3DSIO_TEXKILL: {
      std::string v = dstName(ins.dst.reg);
      if (p_.major == 1 && ins.dst.reg.type == D3DSPR_TEXTURE && p_.version() < 0x104)
        v = stageCoord(ins.dst.reg.index);
      uint8_t mask = p_.major == 1 ? 0x7 : ins.dst.mask;
      std::string cond;
      for (uint32_t c = 0; c < 4; c++) {
        if (mask & (1u << c))
          cond += std::string(cond.empty() ? "" : " || ") + v + "." + kComp[c] + " < 0.0";
      }
      if (!cond.empty())
        line("if (" + cond + ") discard_fragment();");
      return;
    }
    case D3DSIO_TEXBEM:
    case D3DSIO_TEXBEML: {
      uint32_t n = ins.dst.reg.index;
      std::string e = "k.bump_env[" + Num(n) + "]";
      line("{ float4 du = " + S(0) + "; float2 bc = " + stageCoord(n) + ".xy + float2(" + e + ".x * du.x + " + e +
           ".z * du.y, " + e + ".y * du.x + " + e + ".w * du.y);");
      std::string v = sample(n, "float4(bc, 0.0, 1.0)");
      if (ins.opcode == D3DSIO_TEXBEML)
        v = "(" + v + " * float4(float3(saturate(du.z * k.bump_luminance[" + Num(n) + "].x + k.bump_luminance[" +
            Num(n) + "].y)), 1.0))";
      write(ins, v);
      line("}");
      return;
    }
    case D3DSIO_BEM: {
      std::string e = "k.bump_env[" + Num(ins.dst.reg.index) + "]";
      line("{ float4 a = " + S(0) + "; float4 b = " + S(1) + ";");
      write(ins, "float4(a.x + " + e + ".x * b.x + " + e + ".z * b.y, a.y + " + e + ".y * b.x + " + e + ".w * b.y, 0, 0)",
            0x3);
      line("}");
      return;
    }
    case D3DSIO_TEXREG2AR:
      write(ins, sample(ins.dst.reg.index, "float4((" + S(0) + ").wx, 0.0, 1.0)"));
      return;
    case D3DSIO_TEXREG2GB:
      write(ins, sample(ins.dst.reg.index, "float4((" + S(0) + ").yz, 0.0, 1.0)"));
      return;
    case D3DSIO_TEXREG2RGB:
      write(ins, sample(ins.dst.reg.index, "float4((" + S(0) + ").xyz, 1.0)"));
      return;
    case D3DSIO_TEXM3x2PAD:
    case D3DSIO_TEXM3x3PAD:
      line("m3x[" + Num(pad_) + "] = dot(" + stageCoord(ins.dst.reg.index) + ".xyz, (" + S(0) + ").xyz);");
      pad_++;
      return;
    case D3DSIO_TEXM3x2TEX:
    case D3DSIO_TEXM3x2DEPTH:
    case D3DSIO_TEXM3x3TEX:
    case D3DSIO_TEXM3x3:
    case D3DSIO_TEXM3x3SPEC:
    case D3DSIO_TEXM3x3VSPEC: {
      uint32_t n = ins.dst.reg.index;
      line("m3x[" + Num(pad_) + "] = dot(" + stageCoord(n) + ".xyz, (" + S(0) + ").xyz);");
      pad_ = 0;
      if (ins.opcode == D3DSIO_TEXM3x2TEX) {
        write(ins, sample(n, "float4(m3x[0], m3x[1], 0.0, 1.0)"));
      } else if (ins.opcode == D3DSIO_TEXM3x2DEPTH) {
        line("oDepth = float4(m3x[1] != 0.0 ? saturate(m3x[0] / m3x[1]) : 1.0);");
        write(ins, "float4(m3x[0], m3x[1], 0.0, 1.0)");
      } else if (ins.opcode == D3DSIO_TEXM3x3TEX) {
        write(ins, sample(n, "float4(m3x[0], m3x[1], m3x[2], 1.0)"));
      } else if (ins.opcode == D3DSIO_TEXM3x3) {
        write(ins, "float4(m3x[0], m3x[1], m3x[2], 1.0)");
      } else {
        std::string eye = ins.opcode == D3DSIO_TEXM3x3SPEC ? "(" + S(1) + ").xyz"
                                                            : "float3(" + stageCoord(n - 2) + ".w, " +
                                                                  stageCoord(n - 1) + ".w, " + stageCoord(n) + ".w)";
        line("{ float3 nv = float3(m3x[0], m3x[1], m3x[2]); float3 ev = " + eye + ";");
        line("  float3 rv = 2.0 * nv * dot(nv, ev) / max(dot(nv, nv), 1e-30) - ev;");
        write(ins, sample(n, "float4(rv, 1.0)"));
        line("}");
      }
      return;
    }
    case D3DSIO_TEXDP3TEX:
      write(ins, sample(ins.dst.reg.index, "float4(dot(" + stageCoord(ins.dst.reg.index) + ".xyz, (" + S(0) +
                                               ").xyz), 0.0, 0.0, 1.0)"));
      return;
    case D3DSIO_TEXDP3:
      write(ins, "float4(dot(" + stageCoord(ins.dst.reg.index) + ".xyz, (" + S(0) + ").xyz))");
      return;
    case D3DSIO_TEXDEPTH:
      line("oDepth = float4(" + dstName(ins.dst.reg) + ".y != 0.0 ? saturate(" + dstName(ins.dst.reg) + ".x / " +
           dstName(ins.dst.reg) + ".y) : 1.0);");
      return;
    default:
      fail("opcode " + Num(ins.opcode));
      return;
    }
  }

  const D3D9ShaderProgram &p_;
  Scan s_;
  std::string *body_ = nullptr;
  int indent_ = 1;
  int depth_ = 0;
  int loops_ = 0;
  uint32_t calls_ = 0;
  uint32_t pad_ = 0;
  bool ok_ = true;
  std::string reason_;
};

constexpr std::string_view kShaderHelpers = R"(
static float4 d3d9_divide(float4 v, float d) { return d != 0.0 ? v / d : v; }
)";

std::string
VSConstantsStruct() {
  return "struct VSConstants {\n  float4 f[" + Num(kD3D9VSFloatConstants) + "];\n  int4 i[" +
         Num(kD3D9ShaderIntConstants) + "];\n  uint b[" + Num(kD3D9ShaderBoolConstants) +
         "];\n  float4 viewport;\n  float4 clip_planes[" + Num(kD3D9ShaderClipPlanes) +
         "];\n  float4 point_size;\n  uint strides[16];\n};\n\n";
}

std::string
PSConstantsStruct() {
  return "struct PSConstants {\n  float4 f[" + Num(kD3D9PSFloatConstants) + "];\n  int4 i[" +
         Num(kD3D9ShaderIntConstants) + "];\n  uint b[" + Num(kD3D9ShaderBoolConstants) +
         "];\n  float4 bump_env[8];\n  float4 bump_luminance[8];\n  float4 lod_bias[" + Num(kD3D9PSSamplers) +
         "];\n  float4 alpha_ref;\n  float4 fog_color;\n  float4 fog_params;\n};\n\n";
}

void
Fail(const D3D9ShaderProgram &p, const Writer &w) {
  WARN("d3d9: ", p.pixel ? "ps" : "vs", "_", uint32_t(p.major), "_", uint32_t(p.minor),
       " can't be translated: ", w.reason());
}

// vs 3.0 outputs by semantic; vs 1.1-2.x by register.
struct VSOutput {
  std::string name; // link name
  std::string value;
  bool fog;
};

std::vector<VSOutput>
VSOutputs(const D3D9ShaderProgram &vs, const Scan &s) {
  std::vector<VSOutput> out;
  if (vs.major >= 3) {
    for (auto &[reg, d] : s.outputs) {
      if (!IsInterpolated(d.usage))
        continue;
      bool fog = d.usage == D3DDECLUSAGE_FOG && d.index == 0;
      out.push_back({LinkName(d.usage, d.index), "o" + Num(reg), fog});
    }
    return out;
  }
  out.push_back({"diffuse", "saturate(oD0)", false});
  out.push_back({"specular", "saturate(oD1)", false});
  for (uint32_t i = 0; i < kTexCoords; i++)
    out.push_back({"tc" + Num(i), "oT" + Num(i), false});
  out.push_back({"fog", "oFog", true});
  return out;
}

} // namespace

std::vector<D3D9ShaderInput>
D3D9VertexShaderInputs(const D3D9ShaderProgram &vs) {
  std::vector<D3D9ShaderInput> inputs;
  for (auto &ins : vs.instructions) {
    if (ins.opcode == D3DSIO_DCL && ins.dst.reg.type == D3DSPR_INPUT && ins.dst.reg.index < 16)
      inputs.push_back({uint8_t(ins.dst.reg.index), ins.usage, ins.usage_index});
  }
  return inputs;
}

D3D9ShaderSemantics
D3D9VertexShaderOutputs(const D3D9ShaderProgram &vs) {
  D3D9ShaderSemantics s = {};
  s.set(D3DDECLUSAGE_COLOR, 0);
  s.set(D3DDECLUSAGE_COLOR, 1);
  s.set(D3DDECLUSAGE_FOG, 0);
  for (uint32_t i = 0; i < kTexCoords; i++)
    s.set(D3DDECLUSAGE_TEXCOORD, i);
  if (vs.major >= 3) {
    for (auto &ins : vs.instructions) {
      if (ins.opcode == D3DSIO_DCL && ins.dst.reg.type == D3DSPR_OUTPUT && IsInterpolated(ins.usage))
        s.set(ins.usage, ins.usage_index);
    }
  }
  return s;
}

std::string
D3D9VertexShaderMSL(const D3D9ShaderProgram &vs, const D3D9VSKey &key) {
  Writer w(vs);
  w.vs_key = &key;
  if (!w.scan()) {
    Fail(vs, w);
    return {};
  }
  auto &s = w.info();
  std::string body;
  if (!w.writeBody(body)) {
    Fail(vs, w);
    return {};
  }

  std::string src(D3D9MSLPrelude());
  src += kShaderHelpers;
  src += VSConstantsStruct();

  auto outputs = VSOutputs(vs, s);
  // The always-present names come first, so the fixed-function pixel stage finds them.
  std::map<std::string, bool> names;
  src += "struct VOut {\n  float4 position [[position]];\n";
  for (const char *n : {"diffuse", "specular"}) {
    src += std::string("  float4 ") + n + " [[user(" + n + ")]];\n";
    names[n] = true;
  }
  for (uint32_t i = 0; i < kTexCoords; i++) {
    src += "  float4 tc" + Num(i) + " [[user(tc" + Num(i) + ")]];\n";
    names["tc" + Num(i)] = true;
  }
  src += "  float fog [[user(fog)]];\n";
  names["fog"] = true;
  for (auto &o : outputs) {
    if (names.count(o.name))
      continue;
    names[o.name] = true;
    src += "  float4 " + o.name + " [[user(" + o.name + ")]];\n";
  }
  if (key.points)
    src += "  float point_size [[point_size]];\n";
  if (key.clip_planes)
    src += "  float clip [[clip_distance]] [" + Num(kD3D9ShaderClipPlanes) + "];\n";
  src += "};\n\n";

  src += "vertex VOut d3d9_vs(uint vid [[vertex_id]], constant VSConstants &k [[buffer(16)]]";
  uint32_t streams = 0;
  for (auto &in : key.inputs)
    if (in.type != D3DDECLTYPE_UNUSED)
      streams |= 1u << in.stream;
  for (uint32_t i = 0; i < 16; i++)
    if (streams & (1u << i))
      src += ", device const uchar *stream" + Num(i) + " [[buffer(" + Num(i) + ")]]";
  for (uint32_t i = 0; i < kD3D9VSSamplers; i++) {
    if (w.sampler_used[i])
      src += std::string(", ") + D3D9TextureTypeMSL(key.samplers[i].texture) + " t_" + Num(i) + " [[texture(" +
             Num(i) + ")]]";
  }
  src += ") {\n  VOut out;\n";
  for (uint32_t i = 0; i < kD3D9VSSamplers; i++) {
    if (w.sampler_used[i])
      src += "  " + D3D9SamplerDeclaration("smp" + Num(i), key.samplers[i]) + "\n";
  }
  for (auto &[reg, d] : s.inputs) {
    if (reg < 16)
      src += "  float4 v" + Num(reg) + " = " + D3D9VertexFetch(key.inputs[reg], "k.strides", "float4(0, 0, 0, 1)") +
             ";\n";
  }
  src += w.locals(Num(kD3D9VSFloatConstants).c_str());
  src += "  float4 oPos = float4(0), oFog = float4(1), oPts = float4(0), oD0 = float4(0), oD1 = float4(0);\n";
  for (uint32_t i = 0; i < kTexCoords; i++)
    src += "  float4 oT" + Num(i) + " = float4(0);\n";
  if (vs.major >= 3) {
    for (uint32_t i = 0; i < kVSOutputs; i++)
      src += "  float4 o" + Num(i) + " = float4(0);\n";
  }
  src += body;

  std::string pos = "oPos", psize = "oPts";
  if (vs.major >= 3) {
    pos = "float4(0, 0, 0, 1)";
    for (auto &[reg, d] : s.outputs) {
      if (d.usage == D3DDECLUSAGE_POSITION && d.index == 0)
        pos = "o" + Num(reg);
      if (d.usage == D3DDECLUSAGE_PSIZE)
        psize = "o" + Num(reg);
    }
  }
  src += "  float4 pos = " + pos + ";\n";
  if (key.clip_planes) {
    for (uint32_t i = 0; i < kD3D9ShaderClipPlanes; i++)
      src += "  out.clip[" + Num(i) + "] = " +
             ((key.clip_planes & (1u << i)) ? "dot(pos, k.clip_planes[" + Num(i) + "])" : std::string("1.0")) + ";\n";
  }
  src += "  out.position = d3d9_pixel_center(pos, k.viewport);\n";
  src += "  out.diffuse = float4(0);\n  out.specular = float4(0);\n  out.fog = 1.0;\n";
  for (uint32_t i = 0; i < kTexCoords; i++)
    src += "  out.tc" + Num(i) + " = float4(0);\n";
  for (auto &o : outputs) {
    if (o.fog) {
      src += "  out.fog = " + o.value + ".x;\n";
    } else {
      src += "  out." + o.name + " = " + o.value + ";\n";
    }
  }
  if (key.fog_table)
    src += "  out.fog = pos.w != 0.0 ? pos.z / pos.w : pos.z;\n";
  if (key.points) {
    std::string size = s.writes_point_size ? psize + ".x" : "k.point_size.x";
    src += "  out.point_size = clamp(" + size + ", k.point_size.y, k.point_size.z);\n";
  }
  src += "  return out;\n}\n";
  return src;
}

std::string
D3D9PixelShaderMSL(const D3D9ShaderProgram &ps, const D3D9PSKey &key) {
  Writer w(ps);
  w.ps_key = &key;
  if (!w.scan()) {
    Fail(ps, w);
    return {};
  }
  auto &s = w.info();
  std::string body;
  if (!w.writeBody(body)) {
    Fail(ps, w);
    return {};
  }

  // The inputs the shader reads and the vertex stage writes; the rest read 0.
  struct Input {
    std::string local;
    uint32_t usage, index;
    bool centroid;
  };
  std::vector<Input> inputs;
  if (ps.major >= 3) {
    for (auto &[reg, d] : s.inputs)
      inputs.push_back({"v" + Num(reg), d.usage, d.index, d.centroid});
  } else {
    for (uint32_t i = 0; i < 2; i++) {
      auto it = s.inputs.find(i);
      inputs.push_back({"v" + Num(i), D3DDECLUSAGE_COLOR, i, it != s.inputs.end() && it->second.centroid});
    }
    for (uint32_t i = 0; i < kTexCoords; i++) {
      auto it = s.texcoords.find(i);
      bool centroid = it != s.texcoords.end() && it->second.centroid;
      inputs.push_back({ps.major == 1 ? "tc_in" + Num(i) : "t" + Num(i), D3DDECLUSAGE_TEXCOORD, i, centroid});
    }
  }
  bool fog = ps.major < 3 && key.fog_enable;

  std::string src(D3D9MSLPrelude());
  src += kShaderHelpers;
  src += PSConstantsStruct();
  src += "struct FIn {\n  float4 position [[position]];\n";
  std::map<std::string, bool> members;
  for (auto &in : inputs) {
    if (!key.linked.has(in.usage, in.index))
      continue;
    std::string name = LinkName(in.usage, in.index);
    if (members.count(name))
      continue;
    members[name] = true;
    bool color = in.usage == D3DDECLUSAGE_COLOR;
    std::string qualifier = color && key.flat ? " [[flat]]" : in.centroid ? " [[centroid_perspective]]" : "";
    std::string type = name == "fog" ? "float" : "float4";
    src += "  " + type + " " + name + " [[user(" + name + ")]]" + qualifier + ";\n";
  }
  if (fog && !members.count("fog") && key.linked.has(D3DDECLUSAGE_FOG, 0)) {
    members["fog"] = true;
    src += "  float fog [[user(fog)]];\n";
  }
  src += "};\n\n";
  src += "struct POut {\n  float4 color [[color(0)]];\n";
  if (s.writes_depth)
    src += "  float depth [[depth(any)]];\n";
  src += "};\n\n";

  src += "fragment POut d3d9_ps(FIn in [[stage_in]], bool front [[front_facing]], constant PSConstants &k "
         "[[buffer(16)]]";
  for (uint32_t i = 0; i < kD3D9PSSamplers; i++) {
    if (!w.sampler_used[i])
      continue;
    src += std::string(", ") + D3D9TextureTypeMSL(key.samplers[i].texture) + " t_" + Num(i) + " [[texture(" + Num(i) +
           ")]]";
  }
  src += ") {\n";
  for (uint32_t i = 0; i < kD3D9PSSamplers; i++) {
    if (w.sampler_used[i])
      src += "  " + D3D9SamplerDeclaration("smp" + Num(i), key.samplers[i]) + "\n";
  }
  src += "  float4 vpos = float4(in.position.xy - 0.5, 0.0, 0.0);\n";
  src += "  float4 vface = float4(front ? 1.0 : -1.0);\n";
  for (auto &in : inputs) {
    std::string name = LinkName(in.usage, in.index);
    std::string v = !members.count(name) ? "float4(0)" : name == "fog" ? "float4(in.fog)" : "in." + name;
    src += "  float4 " + in.local + " = " + v + ";\n";
  }
  if (ps.major == 1) {
    for (uint32_t i = 0; i < kTexCoords; i++)
      src += "  float4 t" + Num(i) + " = tc_in" + Num(i) + ";\n";
  }
  src += w.locals(Num(kD3D9PSFloatConstants).c_str());
  src += "  float m3x[3] = {0, 0, 0};\n";
  src += "  float4 oC0 = float4(0), oC1 = float4(0), oC2 = float4(0), oC3 = float4(0);\n";
  src += "  float4 oDepth = float4(in.position.z);\n";
  src += body;
  src += "  POut out;\n";
  src += std::string("  float4 color = ") + (ps.major == 1 ? "r0" : "oC0") + ";\n";
  if (fog) {
    std::string f = !members.count("fog") ? "1.0"
                    : key.fog_table_mode != D3DFOG_NONE
                        ? "d3d9_fog_factor(" + Num(key.fog_table_mode) + ", in.fog, k.fog_params)"
                        : std::string("saturate(in.fog)");
    src += "  color.rgb = mix(k.fog_color.rgb, color.rgb, " + f + ");\n";
  }
  if (key.alpha_func) {
    src += "  if (!d3d9_compare(" + Num(key.alpha_func) + ", round(saturate(color.a) * 255.0), k.alpha_ref.x))\n";
    src += "    discard_fragment();\n";
  }
  src += "  out.color = color;\n";
  if (s.writes_depth)
    src += "  out.depth = oDepth.x;\n";
  src += "  return out;\n}\n";
  return src;
}

} // namespace dxmt

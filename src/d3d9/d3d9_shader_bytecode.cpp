#include "d3d9_shader_bytecode.hpp"
#include "log/log.hpp"

namespace dxmt {

namespace {

// Token counts after the instruction token; DCL, DEF, DEFI and DEFB are read on their own.
struct OpcodeShape {
  uint8_t dst;
  uint8_t src;
};

bool
Shape(uint16_t op, const D3D9ShaderProgram &p, OpcodeShape &shape) {
  uint32_t v = p.version();
  switch (op) {
  case D3DSIO_NOP:
  case D3DSIO_RET:
  case D3DSIO_ENDLOOP:
  case D3DSIO_ENDREP:
  case D3DSIO_ELSE:
  case D3DSIO_ENDIF:
  case D3DSIO_BREAK:
  case D3DSIO_PHASE:
    shape = {0, 0};
    return true;
  case D3DSIO_CALL:
  case D3DSIO_LABEL:
  case D3DSIO_REP:
  case D3DSIO_IF:
  case D3DSIO_BREAKP:
    shape = {0, 1};
    return true;
  case D3DSIO_CALLNZ:
  case D3DSIO_LOOP:
  case D3DSIO_IFC:
  case D3DSIO_BREAKC:
    shape = {0, 2};
    return true;
  case D3DSIO_MOV:
  case D3DSIO_RCP:
  case D3DSIO_RSQ:
  case D3DSIO_EXP:
  case D3DSIO_LOG:
  case D3DSIO_LIT:
  case D3DSIO_FRC:
  case D3DSIO_ABS:
  case D3DSIO_NRM:
  case D3DSIO_MOVA:
  case D3DSIO_EXPP:
  case D3DSIO_LOGP:
  case D3DSIO_DSX:
  case D3DSIO_DSY:
  case D3DSIO_TEXBEM:
  case D3DSIO_TEXBEML:
  case D3DSIO_TEXREG2AR:
  case D3DSIO_TEXREG2GB:
  case D3DSIO_TEXREG2RGB:
  case D3DSIO_TEXM3x2PAD:
  case D3DSIO_TEXM3x2TEX:
  case D3DSIO_TEXM3x3PAD:
  case D3DSIO_TEXM3x3TEX:
  case D3DSIO_TEXM3x3VSPEC:
  case D3DSIO_TEXDP3TEX:
  case D3DSIO_TEXM3x2DEPTH:
  case D3DSIO_TEXDP3:
  case D3DSIO_TEXM3x3:
    shape = {1, 1};
    return true;
  case D3DSIO_ADD:
  case D3DSIO_SUB:
  case D3DSIO_MUL:
  case D3DSIO_DP3:
  case D3DSIO_DP4:
  case D3DSIO_MIN:
  case D3DSIO_MAX:
  case D3DSIO_SLT:
  case D3DSIO_SGE:
  case D3DSIO_DST:
  case D3DSIO_M4x4:
  case D3DSIO_M4x3:
  case D3DSIO_M3x4:
  case D3DSIO_M3x3:
  case D3DSIO_M3x2:
  case D3DSIO_POW:
  case D3DSIO_CRS:
  case D3DSIO_BEM:
  case D3DSIO_SETP:
  case D3DSIO_TEXLDL:
  case D3DSIO_TEXM3x3SPEC:
    shape = {1, 2};
    return true;
  case D3DSIO_MAD:
  case D3DSIO_LRP:
  case D3DSIO_CND:
  case D3DSIO_CMP:
  case D3DSIO_DP2ADD:
    shape = {1, 3};
    return true;
  case D3DSIO_SGN:
    shape = {1, uint8_t(v >= 0x300 ? 1 : 3)};
    return true;
  case D3DSIO_SINCOS:
    shape = {1, uint8_t(v >= 0x300 ? 1 : 3)};
    return true;
  case D3DSIO_TEXLDD:
    shape = {1, 4};
    return true;
  case D3DSIO_TEXKILL:
  case D3DSIO_TEXDEPTH:
    shape = {1, 0};
    return true;
  case D3DSIO_TEXCOORD:
    // ps 1.4's texcrd reads a register; 1.0-1.3's texcoord takes its own
    shape = {1, uint8_t(v == 0x104 ? 1 : 0)};
    return true;
  case D3DSIO_TEX:
    // texld: 2.0+ dst, coordinate, sampler; 1.4 dst, coordinate; 1.0-1.3 the register alone
    shape = {1, uint8_t(v >= 0x200 ? 2 : v == 0x104 ? 1 : 0)};
    return true;
  default:
    return false;
  }
}

class Reader {
public:
  Reader(const DWORD *tokens) : tokens_(tokens) {}

  DWORD
  next() {
    return tokens_[pos_++];
  }
  size_t
  pos() const {
    return pos_;
  }
  void
  seek(size_t pos) {
    pos_ = pos;
  }

private:
  const DWORD *tokens_;
  size_t pos_ = 0;
};

constexpr size_t kMaxTokens = 1 << 20;

D3D9ShaderRegister
Register(DWORD t) {
  return {uint8_t(((t & D3DSP_REGTYPE_MASK) >> D3DSP_REGTYPE_SHIFT) | ((t & D3DSP_REGTYPE_MASK2) >> D3DSP_REGTYPE_SHIFT2)),
          uint16_t(t & D3DSP_REGNUM_MASK)};
}

// SM2+ follows a relative operand with the register it adds; vs 1.1 always means a0.x.
D3D9ShaderRelative
Relative(DWORD t, Reader &r, const D3D9ShaderProgram &p) {
  D3D9ShaderRelative rel = {};
  if (!(t & D3DSHADER_ADDRMODE_RELATIVE))
    return rel;
  rel.present = true;
  if (p.major < 2) {
    rel.reg = {D3DSPR_ADDR, 0};
    rel.component = 0;
    return rel;
  }
  DWORD a = r.next();
  rel.reg = Register(a);
  rel.component = uint8_t((a >> D3DVS_SWIZZLE_SHIFT) & 3);
  return rel;
}

D3D9ShaderDst
Dst(Reader &r, const D3D9ShaderProgram &p) {
  DWORD t = r.next();
  D3D9ShaderDst d = {};
  d.reg = Register(t);
  d.mask = uint8_t((t & D3DSP_WRITEMASK_ALL) >> 16);
  d.modifiers = uint8_t((t & D3DSP_DSTMOD_MASK) >> D3DSP_DSTMOD_SHIFT);
  int shift = int((t & D3DSP_DSTSHIFT_MASK) >> D3DSP_DSTSHIFT_SHIFT);
  d.shift = int8_t(shift >= 8 ? shift - 16 : shift);
  d.relative = Relative(t, r, p);
  return d;
}

D3D9ShaderSrc
Src(Reader &r, const D3D9ShaderProgram &p) {
  DWORD t = r.next();
  D3D9ShaderSrc s = {};
  s.reg = Register(t);
  for (uint32_t c = 0; c < 4; c++)
    s.swizzle[c] = uint8_t((t >> (D3DVS_SWIZZLE_SHIFT + 2 * c)) & 3);
  s.modifier = uint8_t((t & D3DSP_SRCMOD_MASK) >> D3DSP_SRCMOD_SHIFT);
  s.relative = Relative(t, r, p);
  return s;
}

} // namespace

bool
D3D9DecodeShader(const DWORD *tokens, D3D9ShaderProgram &out, size_t &size) {
  out = {};
  DWORD version = tokens[0];
  if ((version & 0xffff0000) == 0xfffe0000)
    out.pixel = false;
  else if ((version & 0xffff0000) == 0xffff0000)
    out.pixel = true;
  else
    return false;
  out.major = uint8_t((version >> 8) & 0xff);
  out.minor = uint8_t(version & 0xff);
  uint32_t v = out.version();
  bool known = out.pixel ? (v >= 0x101 && v <= 0x104) || v == 0x200 || v == 0x201 || v == 0x300
                         : v == 0x101 || v == 0x200 || v == 0x201 || v == 0x300;
  if (!known) {
    WARN("d3d9: ", out.pixel ? "ps" : "vs", " version ", uint32_t(out.major), ".", uint32_t(out.minor), " isn't handled");
    return false;
  }

  Reader r(tokens);
  r.next();
  while (r.pos() < kMaxTokens) {
    DWORD t = r.next();
    uint16_t op = uint16_t(t & D3DSI_OPCODE_MASK);
    if (op == D3DSIO_END) {
      size = r.pos() * sizeof(DWORD);
      return true;
    }
    if (op == D3DSIO_COMMENT) {
      r.seek(r.pos() + ((t & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT));
      continue;
    }
    size_t start = r.pos();
    uint32_t length = (t & D3DSI_INSTLENGTH_MASK) >> D3DSI_INSTLENGTH_SHIFT;

    D3D9ShaderInstruction ins = {};
    ins.opcode = op;
    ins.control = uint8_t((t & D3DSP_OPCODESPECIFICCONTROL_MASK) >> D3DSP_OPCODESPECIFICCONTROL_SHIFT);
    ins.predicated = (t & D3DSHADER_INSTRUCTION_PREDICATED) != 0;
    ins.coissue = (t & D3DSI_COISSUE) != 0;

    if (op == D3DSIO_DCL) {
      DWORD d = r.next();
      ins.usage = uint8_t(d & D3DSP_DCL_USAGE_MASK);
      ins.usage_index = uint8_t((d & D3DSP_DCL_USAGEINDEX_MASK) >> D3DSP_DCL_USAGEINDEX_SHIFT);
      ins.texture_type = uint8_t((d & D3DSP_TEXTURETYPE_MASK) >> D3DSP_TEXTURETYPE_SHIFT);
      ins.has_dst = true;
      ins.dst = Dst(r, out);
    } else if (op == D3DSIO_DEF || op == D3DSIO_DEFI || op == D3DSIO_DEFB) {
      ins.has_dst = true;
      ins.dst = Dst(r, out);
      uint32_t count = op == D3DSIO_DEFB ? 1 : 4;
      for (uint32_t i = 0; i < count; i++)
        ins.values[i] = r.next();
    } else {
      OpcodeShape shape;
      if (!Shape(op, out, shape)) {
        WARN("d3d9: shader opcode ", op, " isn't handled");
        return false;
      }
      if (shape.dst) {
        ins.has_dst = true;
        ins.dst = Dst(r, out);
      }
      if (ins.predicated)
        ins.predicate = Src(r, out);
      ins.src_count = shape.src;
      for (uint32_t i = 0; i < shape.src; i++)
        ins.src[i] = Src(r, out);
    }
    if (out.major >= 2 && r.pos() - start != length) {
      WARN("d3d9: shader opcode ", op, " has ", length, " tokens, read ", r.pos() - start);
      return false;
    }
    out.instructions.push_back(ins);
  }
  return false;
}

} // namespace dxmt

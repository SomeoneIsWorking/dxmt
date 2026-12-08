#pragma once

#include "d3d9.h"
#include <cstdint>
#include <vector>

namespace dxmt {

/*
 * A decoded D3D9 shader (vs_1_1-3_0, ps_1_1-3_0). Register types are D3DSPR_*, opcodes
 * D3DSIO_*, source modifiers D3DSPSM_* >> 24 and result modifiers D3DSPDM_* >> 20.
 */

struct D3D9ShaderRegister {
  uint8_t type;
  uint16_t index;
};

// a0.x or aL in `c[a0.x + n]`
struct D3D9ShaderRelative {
  bool present;
  D3D9ShaderRegister reg;
  uint8_t component;
};

struct D3D9ShaderDst {
  D3D9ShaderRegister reg;
  uint8_t mask; // bit 0 x .. bit 3 w
  uint8_t modifiers;
  int8_t shift; // ps 1.x: result times 2^shift
  D3D9ShaderRelative relative;
};

struct D3D9ShaderSrc {
  D3D9ShaderRegister reg;
  uint8_t swizzle[4];
  uint8_t modifier;
  D3D9ShaderRelative relative;
};

struct D3D9ShaderInstruction {
  uint16_t opcode;
  uint8_t control; // comparison of ifc, breakc and setp; texld's project or bias
  bool predicated;
  bool coissue;
  bool has_dst;
  uint8_t src_count;
  D3D9ShaderDst dst;
  D3D9ShaderSrc predicate;
  D3D9ShaderSrc src[4];
  // dcl
  uint8_t usage;
  uint8_t usage_index;
  uint8_t texture_type; // D3DSTT_* >> 27 for a sampler
  // def, defi, defb
  uint32_t values[4];
};

struct D3D9ShaderProgram {
  bool pixel;
  uint8_t major;
  uint8_t minor;
  std::vector<D3D9ShaderInstruction> instructions;

  uint32_t
  version() const {
    return uint32_t(major) << 8 | minor;
  }
};

// Decodes a token stream; false for one it can't. `size` is its length in bytes, END included.
bool D3D9DecodeShader(const DWORD *tokens, D3D9ShaderProgram &out, size_t &size);

} // namespace dxmt

#pragma once

#include "d3d9.h"

namespace dxmt {

// D3D matrices transform row vectors: v' = v * M.
inline D3DMATRIX
D3D9Multiply(const D3DMATRIX &a, const D3DMATRIX &b) {
  D3DMATRIX r;
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 4; j++) {
      r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
    }
  }
  return r;
}

inline D3DMATRIX
D3D9Transpose(const D3DMATRIX &a) {
  D3DMATRIX r;
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 4; j++) {
      r.m[i][j] = a.m[j][i];
    }
  }
  return r;
}

// The inverse by cofactors; a singular matrix gives the identity.
D3DMATRIX D3D9Inverse(const D3DMATRIX &a);

// Row vector (x, y, z, w) times M.
inline void
D3D9Transform(const float v[4], const D3DMATRIX &m, float out[4]) {
  for (int j = 0; j < 4; j++) {
    out[j] = v[0] * m.m[0][j] + v[1] * m.m[1][j] + v[2] * m.m[2][j] + v[3] * m.m[3][j];
  }
}

} // namespace dxmt

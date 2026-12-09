/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_shader.h, at commit
 * 4e89ac3885be2362e8a4b5721487e63050b15d38.
 *
 * Copyright (c) 2017 Philip Rebohle
 * Copyright (c) 2019 Joshua Ashton
 * Copyright (c) 2019 Robin Kertels
 * Copyright (c) 2023 Jeffrey Ellison
 *
 * Licensed under the zlib/libpng license, see src/util/dxvk.LICENSE.
 *
 * Altered for DXMT: the dxmt namespace and DXMT's util headers.
 */

#pragma once

#include "d3d8_include.hpp"
#include "d3d8_options.hpp"

namespace dxmt {

  struct D3D9VertexShaderCode {
    d3d9::D3DVERTEXELEMENT9 declaration[MAXD3DDECLLENGTH + 1];
    std::vector<DWORD> function;
  };

  struct D3D8VertexShaderInfo {
    Com<d3d9::IDirect3DVertexDeclaration9>  pVertexDecl;
    Com<d3d9::IDirect3DVertexShader9>       pVertexShader;
    std::vector<DWORD>                      declaration;
    std::vector<DWORD>                      function;
  };

  HRESULT TranslateVertexShader8(
    const DWORD*          pDeclaration,
    const DWORD*          pFunction,
    const D3D8Options&    overrides,
    D3D9VertexShaderCode& pTranslatedVS);

}

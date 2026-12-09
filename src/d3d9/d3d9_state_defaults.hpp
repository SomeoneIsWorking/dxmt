/*
 * Default D3D9 device state, adapted from DXVK (https://github.com/doitsujin/dxvk),
 * src/d3d9/d3d9_device.cpp, D3D9DeviceEx::ResetState, at commit
 * ac01fcec0d7d0ecd526694bcf6bbe1dd51f4e7b6.
 *
 * Copyright (c) 2017 Philip Rebohle
 * Copyright (c) 2019 Joshua Ashton
 * Copyright (c) 2019 Robin Kertels
 * Copyright (c) 2023 Jeffrey Ellison
 *
 * Licensed under the zlib/libpng license, see src/util/dxvk.LICENSE.
 *
 * Altered for DXMT: the values are written into plain arrays indexed by the
 * D3D9 enums instead of DXVK's state object, and nothing is bound here.
 */

#pragma once

#include "d3d9.h"

namespace dxmt {

constexpr unsigned kD3D9RenderStateCount = 256;
constexpr unsigned kD3D9TextureStageCount = 8;
constexpr unsigned kD3D9TextureStageStateCount = 33; // D3DTSS_CONSTANT + 1
constexpr unsigned kD3D9SamplerCount = 21;           // 16 pixel + D3DDMAPSAMPLER + 4 vertex
constexpr unsigned kD3D9VertexSamplerSlot = 17;      // D3DVERTEXTEXTURESAMPLER0's slot
constexpr unsigned kD3D9SamplerStateCount = 14;      // D3DSAMP_DMAPOFFSET + 1

struct D3D9DefaultStateArrays {
  DWORD (&render_states)[kD3D9RenderStateCount];
  DWORD (&texture_stage_states)[kD3D9TextureStageCount][kD3D9TextureStageStateCount];
  DWORD (&sampler_states)[kD3D9SamplerCount][kD3D9SamplerStateCount];
};

// `d3d8` takes D3D8's defaults where they differ.
void D3D9InitDefaultState(const D3D9DefaultStateArrays &state, bool auto_depth_stencil, bool d3d8);

} // namespace dxmt

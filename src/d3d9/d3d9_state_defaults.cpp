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
 * D3D9 enums instead of DXVK's state object, the bind calls are dropped,
 * D3DRS_POINTSIZE_MAX uses a fixed limit instead of the Vulkan device limit,
 * and the D3D8 compatibility branch is gone.
 */

#include "d3d9_state_defaults.hpp"
#include <cstring>

namespace dxmt {

static DWORD
FloatBits(float f) {
  DWORD d;
  std::memcpy(&d, &f, sizeof(d));
  return d;
}

void
D3D9InitDefaultState(const D3D9DefaultStateArrays &state, bool auto_depth_stencil) {
  auto &rs = state.render_states;
  std::memset(rs, 0, sizeof(rs));

  rs[D3DRS_SEPARATEALPHABLENDENABLE] = FALSE;
  rs[D3DRS_ALPHABLENDENABLE] = FALSE;
  rs[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
  rs[D3DRS_BLENDOPALPHA] = D3DBLENDOP_ADD;
  rs[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
  rs[D3DRS_DESTBLENDALPHA] = D3DBLEND_ZERO;
  rs[D3DRS_COLORWRITEENABLE] = 0x0000000f;
  rs[D3DRS_COLORWRITEENABLE1] = 0x0000000f;
  rs[D3DRS_COLORWRITEENABLE2] = 0x0000000f;
  rs[D3DRS_COLORWRITEENABLE3] = 0x0000000f;
  rs[D3DRS_SRCBLEND] = D3DBLEND_ONE;
  rs[D3DRS_SRCBLENDALPHA] = D3DBLEND_ONE;

  rs[D3DRS_BLENDFACTOR] = 0xffffffff;

  rs[D3DRS_ZENABLE] = auto_depth_stencil ? D3DZB_TRUE : D3DZB_FALSE;
  rs[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
  rs[D3DRS_TWOSIDEDSTENCILMODE] = FALSE;
  rs[D3DRS_ZWRITEENABLE] = TRUE;
  rs[D3DRS_STENCILENABLE] = FALSE;
  rs[D3DRS_STENCILFAIL] = D3DSTENCILOP_KEEP;
  rs[D3DRS_STENCILZFAIL] = D3DSTENCILOP_KEEP;
  rs[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
  rs[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
  rs[D3DRS_CCW_STENCILFAIL] = D3DSTENCILOP_KEEP;
  rs[D3DRS_CCW_STENCILZFAIL] = D3DSTENCILOP_KEEP;
  rs[D3DRS_CCW_STENCILPASS] = D3DSTENCILOP_KEEP;
  rs[D3DRS_CCW_STENCILFUNC] = D3DCMP_ALWAYS;
  rs[D3DRS_STENCILMASK] = 0xFFFFFFFF;
  rs[D3DRS_STENCILWRITEMASK] = 0xFFFFFFFF;

  rs[D3DRS_STENCILREF] = 0;

  rs[D3DRS_FILLMODE] = D3DFILL_SOLID;
  rs[D3DRS_CULLMODE] = D3DCULL_CCW;
  rs[D3DRS_DEPTHBIAS] = FloatBits(0.0f);
  rs[D3DRS_SLOPESCALEDEPTHBIAS] = FloatBits(0.0f);

  rs[D3DRS_SCISSORTESTENABLE] = FALSE;

  rs[D3DRS_ALPHATESTENABLE] = FALSE;
  rs[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
  rs[D3DRS_ALPHAREF] = 0;

  rs[D3DRS_MULTISAMPLEANTIALIAS] = TRUE;
  rs[D3DRS_MULTISAMPLEMASK] = 0xffffffff;

  rs[D3DRS_TEXTUREFACTOR] = 0xffffffff;

  rs[D3DRS_DIFFUSEMATERIALSOURCE] = D3DMCS_COLOR1;
  rs[D3DRS_SPECULARMATERIALSOURCE] = D3DMCS_COLOR2;
  rs[D3DRS_AMBIENTMATERIALSOURCE] = D3DMCS_MATERIAL;
  rs[D3DRS_EMISSIVEMATERIALSOURCE] = D3DMCS_MATERIAL;
  rs[D3DRS_LIGHTING] = TRUE;
  rs[D3DRS_COLORVERTEX] = TRUE;
  rs[D3DRS_LOCALVIEWER] = TRUE;
  rs[D3DRS_RANGEFOGENABLE] = FALSE;
  rs[D3DRS_NORMALIZENORMALS] = FALSE;

  rs[D3DRS_SPECULARENABLE] = FALSE;

  rs[D3DRS_AMBIENT] = 0;

  rs[D3DRS_FOGENABLE] = FALSE;
  rs[D3DRS_FOGCOLOR] = 0;
  rs[D3DRS_FOGTABLEMODE] = D3DFOG_NONE;
  rs[D3DRS_FOGSTART] = FloatBits(0.0f);
  rs[D3DRS_FOGEND] = FloatBits(1.0f);
  rs[D3DRS_FOGDENSITY] = FloatBits(1.0f);
  rs[D3DRS_FOGVERTEXMODE] = D3DFOG_NONE;

  rs[D3DRS_CLIPPLANEENABLE] = 0;

  rs[D3DRS_POINTSPRITEENABLE] = FALSE;
  rs[D3DRS_POINTSCALEENABLE] = FALSE;
  rs[D3DRS_POINTSCALE_A] = FloatBits(1.0f);
  rs[D3DRS_POINTSCALE_B] = FloatBits(0.0f);
  rs[D3DRS_POINTSCALE_C] = FloatBits(0.0f);
  rs[D3DRS_POINTSIZE] = FloatBits(1.0f);
  rs[D3DRS_POINTSIZE_MIN] = FloatBits(1.0f);
  rs[D3DRS_POINTSIZE_MAX] = FloatBits(256.0f);

  rs[D3DRS_SRGBWRITEENABLE] = 0;

  rs[D3DRS_SHADEMODE] = D3DSHADE_GOURAUD;

  rs[D3DRS_VERTEXBLEND] = D3DVBF_DISABLE;
  rs[D3DRS_INDEXEDVERTEXBLENDENABLE] = FALSE;
  rs[D3DRS_TWEENFACTOR] = FloatBits(0.0f);

  rs[D3DRS_LASTPIXEL] = TRUE;
  rs[D3DRS_DITHERENABLE] = FALSE;
  rs[D3DRS_WRAP0] = 0;
  rs[D3DRS_WRAP1] = 0;
  rs[D3DRS_WRAP2] = 0;
  rs[D3DRS_WRAP3] = 0;
  rs[D3DRS_WRAP4] = 0;
  rs[D3DRS_WRAP5] = 0;
  rs[D3DRS_WRAP6] = 0;
  rs[D3DRS_WRAP7] = 0;
  rs[D3DRS_CLIPPING] = TRUE;
  rs[D3DRS_PATCHEDGESTYLE] = D3DPATCHEDGE_DISCRETE;
  rs[D3DRS_DEBUGMONITORTOKEN] = D3DDMT_ENABLE;
  rs[D3DRS_POSITIONDEGREE] = D3DDEGREE_CUBIC;
  rs[D3DRS_NORMALDEGREE] = D3DDEGREE_LINEAR;
  rs[D3DRS_ANTIALIASEDLINEENABLE] = FALSE;
  rs[D3DRS_MINTESSELLATIONLEVEL] = FloatBits(1.0f);
  rs[D3DRS_MAXTESSELLATIONLEVEL] = FloatBits(1.0f);
  rs[D3DRS_ADAPTIVETESS_X] = FloatBits(0.0f);
  rs[D3DRS_ADAPTIVETESS_Y] = FloatBits(0.0f);
  rs[D3DRS_ADAPTIVETESS_Z] = FloatBits(1.0f);
  rs[D3DRS_ADAPTIVETESS_W] = FloatBits(0.0f);
  rs[D3DRS_ENABLEADAPTIVETESSELLATION] = FALSE;
  rs[D3DRS_WRAP8] = 0;
  rs[D3DRS_WRAP9] = 0;
  rs[D3DRS_WRAP10] = 0;
  rs[D3DRS_WRAP11] = 0;
  rs[D3DRS_WRAP12] = 0;
  rs[D3DRS_WRAP13] = 0;
  rs[D3DRS_WRAP14] = 0;
  rs[D3DRS_WRAP15] = 0;

  auto &tss = state.texture_stage_states;
  std::memset(tss, 0, sizeof(tss));
  for (unsigned i = 0; i < kD3D9TextureStageCount; i++) {
    auto &stage = tss[i];
    stage[D3DTSS_COLOROP] = i == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
    stage[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
    stage[D3DTSS_COLORARG2] = D3DTA_CURRENT;
    stage[D3DTSS_ALPHAOP] = i == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
    stage[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
    stage[D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
    stage[D3DTSS_BUMPENVMAT00] = FloatBits(0.0f);
    stage[D3DTSS_BUMPENVMAT01] = FloatBits(0.0f);
    stage[D3DTSS_BUMPENVMAT10] = FloatBits(0.0f);
    stage[D3DTSS_BUMPENVMAT11] = FloatBits(0.0f);
    stage[D3DTSS_TEXCOORDINDEX] = i;
    stage[D3DTSS_BUMPENVLSCALE] = FloatBits(0.0f);
    stage[D3DTSS_BUMPENVLOFFSET] = FloatBits(0.0f);
    stage[D3DTSS_TEXTURETRANSFORMFLAGS] = D3DTTFF_DISABLE;
    stage[D3DTSS_COLORARG0] = D3DTA_CURRENT;
    stage[D3DTSS_ALPHAARG0] = D3DTA_CURRENT;
    stage[D3DTSS_RESULTARG] = D3DTA_CURRENT;
    stage[D3DTSS_CONSTANT] = 0x00000000;
  }

  auto &ss = state.sampler_states;
  std::memset(ss, 0, sizeof(ss));
  for (unsigned i = 0; i < kD3D9SamplerCount; i++) {
    auto &sampler = ss[i];
    sampler[D3DSAMP_ADDRESSU] = D3DTADDRESS_WRAP;
    sampler[D3DSAMP_ADDRESSV] = D3DTADDRESS_WRAP;
    sampler[D3DSAMP_ADDRESSW] = D3DTADDRESS_WRAP;
    sampler[D3DSAMP_BORDERCOLOR] = 0x00000000;
    sampler[D3DSAMP_MAGFILTER] = D3DTEXF_POINT;
    sampler[D3DSAMP_MINFILTER] = D3DTEXF_POINT;
    sampler[D3DSAMP_MIPFILTER] = D3DTEXF_NONE;
    sampler[D3DSAMP_MIPMAPLODBIAS] = FloatBits(0.0f);
    sampler[D3DSAMP_MAXMIPLEVEL] = 0;
    sampler[D3DSAMP_MAXANISOTROPY] = 1;
    sampler[D3DSAMP_SRGBTEXTURE] = 0;
    sampler[D3DSAMP_ELEMENTINDEX] = 0;
    sampler[D3DSAMP_DMAPOFFSET] = 0;
  }
}

} // namespace dxmt

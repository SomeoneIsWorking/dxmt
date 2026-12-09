/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_options.h, at commit
 * 4e89ac3885be2362e8a4b5721487e63050b15d38.
 *
 * Copyright (c) 2017 Philip Rebohle
 * Copyright (c) 2019 Joshua Ashton
 * Copyright (c) 2019 Robin Kertels
 * Copyright (c) 2023 Jeffrey Ellison
 *
 * Licensed under the zlib/libpng license, see src/util/dxvk.LICENSE.
 *
 * Altered for DXMT: the dxmt namespace, DXMT's util headers and DXMT's Config.
 */

#pragma once

#include "d3d8_include.hpp"
#include "../d3d9/d3d9_bridge.hpp"
#include "config/config.hpp"

#include <vector>
#include <utility>

namespace dxmt {

  struct D3D8Options {

    void parseVsDecl(const std::string& decl);

    D3D8Options() {};

    D3D8Options(const Config& config);

    /// Override application vertex shader declarations.
    std::vector<std::pair<D3DVSDE_REGISTER, D3DVSDT_TYPE>> forceVsDecl;

    /// Place all P8 textures in D3DPOOL_SCRATCH.
    bool placeP8InScratch;

    /// Ignore D3DLOCK_DISCARD on everything except D3DUSAGE_DYNAMIC + D3DUSAGE_WRITEONLY buffers,
    /// and mark all D3DUSAGE_WRITEONLY buffers in D3DPOOL_DEFAULT as D3DUSAGE_DYNAMIC.
    bool forceLegacyBuffers;

    /// Force D3DTTFF_PROJECTED for the necessary stages when a depth texture is bound to slot 0.
    bool shadowPerspectiveDivide;

    /// Keep track of live texture objects and validate them during SetTexture calls.
    bool textureUAFGuard;

  };

}

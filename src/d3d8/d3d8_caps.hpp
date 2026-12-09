/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_caps.h, at commit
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

namespace dxmt::d8caps {

  constexpr uint32_t MAX_TEXTURE_STAGES = 8;
  constexpr uint32_t MAX_STREAMS        = 16;

  // ZBIAS can be an integer from 0 to 16 and needs to be remapped to float
  constexpr float    ZBIAS_SCALE        = -1.0f / ((1u << 16) - 1); // Consider D16 precision
  constexpr float    ZBIAS_SCALE_INV    = 1 / ZBIAS_SCALE;

}

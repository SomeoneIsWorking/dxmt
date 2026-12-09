/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_options.cpp, at commit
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

#include "d3d8_options.hpp"

#include "../d3d9/d3d9_bridge.hpp"
#include "config/config.hpp"
#include "util_string.hpp"

#include <charconv>

namespace dxmt {

  static inline uint32_t parseDword(std::string_view str) {
    uint32_t value = std::numeric_limits<uint32_t>::max();
    std::from_chars(str.data(), str.data() + str.size(), value);
    return value;
  }

  void D3D8Options::parseVsDecl(const std::string& decl) {
    if (decl.empty())
      return;

    if (decl.find_first_of("0123456789") == std::string::npos) {
      Logger::warn(str::format("D3D8: Invalid forceVsDecl value: ", decl));
      Logger::warn("D3D8: Expected numbers.");
      return;
    }

    if (decl.find_first_of(":,;") == std::string::npos) {
      Logger::warn(str::format("D3D8: Invalid forceVsDecl value: ", decl));
      Logger::warn("D3D8: Expected a comma-separated list of colon-separated number pairs.");
      return;
    }

    std::vector<std::string_view> decls = str::split(decl, ":,;");

    if (decls.size() % 2 != 0) {
      Logger::warn(str::format("D3D8: Invalid forceVsDecl value: ", decl));
      Logger::warn("D3D8: Expected an even number of numbers.");
      return;
    }

    for (size_t i = 0; i < decls.size(); i += 2) {
      uint32_t reg = parseDword(decls[i]);
      uint32_t type = parseDword(decls[i+1]);
      if (reg > D3DVSDE_NORMAL2) {
        Logger::warn(str::format("D3D8: Invalid forceVsDecl register number: ", decls[i]));
        return;
      }
      if (type > D3DVSDT_SHORT4) {
        Logger::warn(str::format("D3D8: Invalid forceVsDecl type: ", decls[i+1]));
        return;
      }

      forceVsDecl.emplace_back(D3DVSDE_REGISTER(reg), D3DVSDT_TYPE(type));
    }
  }

  D3D8Options::D3D8Options(const Config& config) {
    auto forceVsDeclStr           = config.getOption<std::string>("d3d8.forceVsDecl",             "");

    this->placeP8InScratch        = config.getOption<bool>       ("d3d8.placeP8InScratch",        false);
    this->forceLegacyBuffers      = config.getOption<bool>       ("d3d8.forceLegacyBuffers",      false);
    this->shadowPerspectiveDivide = config.getOption<bool>       ("d3d8.shadowPerspectiveDivide", false);
    this->textureUAFGuard         = config.getOption<bool>       ("d3d8.textureUAFGuard",         false);

    parseVsDecl(forceVsDeclStr);
  }

}

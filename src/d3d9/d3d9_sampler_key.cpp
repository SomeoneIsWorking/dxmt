#include "d3d9_sampler_key.hpp"
#include "d3d9_image.hpp"
#include "d3d9_renderer.hpp"
#include <algorithm>

namespace dxmt {

namespace {

// Metal has three fixed border colors.
uint8_t
BorderIndex(DWORD color) {
  if (color == 0)
    return 0;
  if ((color & 0x00ffffff) == 0x00ffffff)
    return 2;
  return 1;
}

const char *
FilterName(uint8_t filter) {
  return filter == D3DTEXF_POINT || filter == D3DTEXF_NONE ? "nearest" : "linear";
}

const char *
AddressName(uint8_t address) {
  switch (address) {
  case D3DTADDRESS_MIRROR:
  case D3DTADDRESS_MIRRORONCE:
    return "mirrored_repeat";
  case D3DTADDRESS_CLAMP:
    return "clamp_to_edge";
  case D3DTADDRESS_BORDER:
    return "clamp_to_border";
  default:
    return "repeat";
  }
}

} // namespace

const char *
D3D9TextureTypeMSL(D3D9TextureKind kind) {
  switch (kind) {
  case D3D9TextureKind::Cube:
    return "texturecube<float>";
  case D3D9TextureKind::Volume:
    return "texture3d<float>";
  default:
    return "texture2d<float>";
  }
}

D3D9SamplerKey
D3D9MakeSamplerKey(const D3D9Image &image, const DWORD *ss) {
  D3D9SamplerKey key = {};
  key.texture = image.desc().volume     ? D3D9TextureKind::Volume
                : image.desc().faces == 6 ? D3D9TextureKind::Cube
                                          : D3D9TextureKind::Tex2D;
  key.alpha_one = D3D9FormatHasNoAlpha(image.desc().format);
  key.min_filter = uint8_t(ss[D3DSAMP_MINFILTER]);
  key.mag_filter = uint8_t(ss[D3DSAMP_MAGFILTER]);
  key.mip_filter = uint8_t(ss[D3DSAMP_MIPFILTER]);
  key.address[0] = uint8_t(ss[D3DSAMP_ADDRESSU]);
  key.address[1] = uint8_t(ss[D3DSAMP_ADDRESSV]);
  key.address[2] = uint8_t(ss[D3DSAMP_ADDRESSW]);
  key.border = BorderIndex(ss[D3DSAMP_BORDERCOLOR]);
  if (ss[D3DSAMP_MINFILTER] == D3DTEXF_ANISOTROPIC || ss[D3DSAMP_MAGFILTER] == D3DTEXF_ANISOTROPIC)
    key.max_anisotropy = uint8_t(std::min<DWORD>(std::max<DWORD>(ss[D3DSAMP_MAXANISOTROPY], 1), 16));
  key.max_mip_level = uint8_t(std::min<DWORD>(ss[D3DSAMP_MAXMIPLEVEL], 15));
  return key;
}

std::string
D3D9SamplerDeclaration(const std::string &name, const D3D9SamplerKey &key) {
  static constexpr const char *kBorders[] = {"transparent_black", "opaque_black", "opaque_white"};
  std::string s = "constexpr sampler " + name + "(coord::normalized";
  s += std::string(", min_filter::") + FilterName(key.min_filter);
  s += std::string(", mag_filter::") + FilterName(key.mag_filter);
  s += std::string(", mip_filter::") +
       (key.mip_filter == D3DTEXF_NONE ? "none" : key.mip_filter == D3DTEXF_POINT ? "nearest" : "linear");
  s += std::string(", s_address::") + AddressName(key.address[0]);
  s += std::string(", t_address::") + AddressName(key.address[1]);
  s += std::string(", r_address::") + AddressName(key.address[2]);
  s += std::string(", border_color::") + kBorders[key.border < 3 ? key.border : 1];
  if (key.max_anisotropy > 1)
    s += ", max_anisotropy(" + std::to_string(key.max_anisotropy) + ")";
  if (key.max_mip_level)
    s += ", lod_clamp(" + std::to_string(key.max_mip_level) + ".0, MAXFLOAT)";
  s += ");";
  return s;
}

} // namespace dxmt

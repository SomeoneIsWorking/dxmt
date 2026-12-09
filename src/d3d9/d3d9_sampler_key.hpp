#pragma once

#include "d3d9.h"
#include <cstdint>
#include <string>

namespace dxmt {

class D3D9Image;

enum class D3D9TextureKind : uint8_t {
  None,
  Tex2D,
  Cube,
  Volume,
};

// The Metal texture type a shader declares for a kind, e.g. "texture2d<float>".
const char *D3D9TextureTypeMSL(D3D9TextureKind kind);

// A texture's kind and the sampler state a shader samples it with; compared and hashed as bytes.
struct D3D9SamplerKey {
  D3D9TextureKind texture;
  uint8_t alpha_one; // the texture's format has no alpha: sampled alpha reads 1
  uint8_t min_filter;
  uint8_t mag_filter;
  uint8_t mip_filter;
  uint8_t address[3];
  uint8_t border; // 0 transparent black, 1 opaque black, 2 opaque white
  uint8_t max_anisotropy;
  uint8_t max_mip_level;
};

// The key for sampling `image` with `sampler_states` (one sampler's D3DSAMP_* values).
D3D9SamplerKey D3D9MakeSamplerKey(const D3D9Image &image, const DWORD *sampler_states);

// "constexpr sampler <name>(...);" for a key.
std::string D3D9SamplerDeclaration(const std::string &name, const D3D9SamplerKey &key);

} // namespace dxmt

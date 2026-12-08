#pragma once

#include "Metal.hpp"
#include "d3d9_ff_shader.hpp"
#include <unordered_map>

namespace dxmt {

// What a render pipeline writes and how it blends.
struct D3D9OutputKey {
  WMTPixelFormat color_format;
  WMTPixelFormat depth_format;
  WMTPixelFormat stencil_format;
  uint8_t blend_enable;
  WMTBlendFactor src_rgb;
  WMTBlendFactor dst_rgb;
  WMTBlendOperation op_rgb;
  WMTBlendFactor src_alpha;
  WMTBlendFactor dst_alpha;
  WMTBlendOperation op_alpha;
  uint8_t write_mask;
  uint8_t padding[4];

  bool
  operator==(const D3D9OutputKey &other) const {
    return std::memcmp(this, &other, sizeof(*this)) == 0;
  }
};
static_assert(std::has_unique_object_representations_v<D3D9OutputKey>);

// Builds and keeps the render pipelines and depth-stencil states the device draws with.
class D3D9PipelineCache {
public:
  explicit D3D9PipelineCache(WMT::Device device) : device_(device) {}

  // The fixed-function pipeline for a key, or null if it doesn't compile.
  WMT::RenderPipelineState fixedFunction(const D3D9FFKey &ff, const D3D9OutputKey &output);

  // The pipeline that fills rectangles for Clear: color from the constants, depth from the
  // position. `write_color` off leaves the color target alone.
  WMT::RenderPipelineState clear(const D3D9OutputKey &output);

  // The pipeline StretchRect draws with when it scales or converts.
  WMT::RenderPipelineState blit(const D3D9OutputKey &output, bool linear);

  WMT::DepthStencilState depthStencil(const WMTDepthStencilInfo &info);

private:
  struct Functions {
    WMT::Reference<WMT::Function> vertex;
    WMT::Reference<WMT::Function> fragment;
  };

  template <typename Key> struct BytesHash {
    size_t
    operator()(const Key &key) const {
      auto bytes = reinterpret_cast<const uint8_t *>(&key);
      uint64_t hash = 0xcbf29ce484222325ull;
      for (size_t i = 0; i < sizeof(key); i++) {
        hash ^= bytes[i];
        hash *= 0x100000001b3ull;
      }
      return size_t(hash);
    }
  };

  struct PipelineKey {
    D3D9FFKey ff;
    D3D9OutputKey output;
    bool
    operator==(const PipelineKey &other) const {
      return ff == other.ff && output == other.output;
    }
  };

  struct DepthStencilKey {
    WMTDepthStencilInfo info;
    bool
    operator==(const DepthStencilKey &other) const {
      return std::memcmp(&info, &other.info, sizeof(info)) == 0;
    }
  };

  const Functions *compile(const D3D9FFKey &key);
  WMT::Reference<WMT::RenderPipelineState> build(
      WMT::Function vertex, WMT::Function fragment, const D3D9OutputKey &output, const char *what
  );

  WMT::Device device_;
  std::unordered_map<D3D9FFKey, Functions, D3D9FFKeyHash> functions_;
  std::unordered_map<PipelineKey, WMT::Reference<WMT::RenderPipelineState>, BytesHash<PipelineKey>> pipelines_;
  std::unordered_map<D3D9OutputKey, WMT::Reference<WMT::RenderPipelineState>, BytesHash<D3D9OutputKey>>
      clear_pipelines_;
  Functions clear_functions_;
  std::unordered_map<D3D9OutputKey, WMT::Reference<WMT::RenderPipelineState>, BytesHash<D3D9OutputKey>>
      blit_pipelines_[2];
  WMT::Reference<WMT::Function> blit_vertex_;
  WMT::Reference<WMT::Function> blit_fragment_[2];
  std::unordered_map<DepthStencilKey, WMT::Reference<WMT::DepthStencilState>, BytesHash<DepthStencilKey>>
      depth_stencil_;
};

} // namespace dxmt

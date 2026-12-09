#pragma once

#include "Metal.hpp"
#include "d3d9_ff_shader.hpp"
#include "d3d9_shader.hpp"
#include "d3d9_shader_msl.hpp"
#include "d3d9_trace.hpp"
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
  D3D9PipelineCache(WMT::Device device, D3D9Trace &trace) : device_(device), trace_(trace) {}

  // The fixed-function pipeline for a key, or null if it doesn't compile.
  WMT::RenderPipelineState fixedFunction(const D3D9FFKey &ff, const D3D9OutputKey &output);

  // The fixed-function vertex or fragment function alone, to pair with a shader; null if the
  // key's shader doesn't compile.
  WMT::Function fixedFunctionVertex(const D3D9FFKey &ff);
  WMT::Function fixedFunctionFragment(const D3D9FFKey &ff);

  // A shader's function for a variant key, or null if it doesn't translate or compile.
  WMT::Function vertexShader(const MTLD3D9VertexShader &vs, const D3D9VSKey &key);
  WMT::Function pixelShader(const MTLD3D9PixelShader &ps, const D3D9PSKey &key);

  // The pipeline drawing with a vertex and a fragment function.
  WMT::RenderPipelineState pipeline(WMT::Function vertex, WMT::Function fragment, const D3D9OutputKey &output);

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

  struct VSFunctionKey {
    uint64_t shader;
    D3D9VSKey key;
    uint8_t padding[8];
    bool
    operator==(const VSFunctionKey &other) const {
      return std::memcmp(this, &other, sizeof(*this)) == 0;
    }
  };
  static_assert(std::has_unique_object_representations_v<VSFunctionKey>);

  struct PSFunctionKey {
    uint64_t shader;
    D3D9PSKey key;
    bool
    operator==(const PSFunctionKey &other) const {
      return std::memcmp(this, &other, sizeof(*this)) == 0;
    }
  };
  static_assert(std::has_unique_object_representations_v<PSFunctionKey>);

  struct FunctionPipelineKey {
    obj_handle_t vertex;
    obj_handle_t fragment;
    D3D9OutputKey output;
    bool
    operator==(const FunctionPipelineKey &other) const {
      return vertex == other.vertex && fragment == other.fragment && output == other.output;
    }
  };
  static_assert(std::has_unique_object_representations_v<FunctionPipelineKey>);

  struct DepthStencilKey {
    WMTDepthStencilInfo info;
    bool
    operator==(const DepthStencilKey &other) const {
      return std::memcmp(&info, &other.info, sizeof(info)) == 0;
    }
  };

  const Functions *compile(const D3D9FFKey &key);
  // Compiles `source` and takes `name` from it; null, with the error logged, if it doesn't compile.
  WMT::Reference<WMT::Function> compileFunction(const std::string &source, const char *name, const char *what);
  WMT::Reference<WMT::RenderPipelineState> build(
      WMT::Function vertex, WMT::Function fragment, const D3D9OutputKey &output, const char *what
  );

  // Compiles Metal source into a library, timed in the trace as a cache miss.
  WMT::Reference<WMT::Library> newLibrary(std::string_view source, WMT::Reference<WMT::Error> &error);

  WMT::Device device_;
  D3D9Trace &trace_;
  std::unordered_map<D3D9FFKey, Functions, D3D9FFKeyHash> functions_;
  std::unordered_map<PipelineKey, WMT::Reference<WMT::RenderPipelineState>, BytesHash<PipelineKey>> pipelines_;
  std::unordered_map<VSFunctionKey, WMT::Reference<WMT::Function>, BytesHash<VSFunctionKey>> vs_functions_;
  std::unordered_map<PSFunctionKey, WMT::Reference<WMT::Function>, BytesHash<PSFunctionKey>> ps_functions_;
  std::unordered_map<FunctionPipelineKey, WMT::Reference<WMT::RenderPipelineState>, BytesHash<FunctionPipelineKey>>
      function_pipelines_;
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

#include "d3d9_pipelines.hpp"
#include "log/log.hpp"

namespace dxmt {

namespace {

// Clear fills rectangles given in normalized device coordinates: constants are the color,
// the depth (x) and the rectangles (x0, y0, x1, y1), six vertices each.
constexpr char kClearSource[] = R"(#include <metal_stdlib>
using namespace metal;

vertex float4 d3d9_clear_vs(uint vid [[vertex_id]], constant float4 *c [[buffer(0)]]) {
  float4 r = c[2 + vid / 6];
  const uint2 corners[6] = {uint2(0, 0), uint2(1, 0), uint2(0, 1), uint2(1, 0), uint2(1, 1), uint2(0, 1)};
  uint2 k = corners[vid % 6];
  return float4(k.x ? r.z : r.x, k.y ? r.w : r.y, c[1].x, 1.0);
}

fragment float4 d3d9_clear_ps(constant float4 *c [[buffer(0)]]) {
  return c[0];
}
)";

// StretchRect with scaling or a format change: constants are the destination rectangle in
// normalized device coordinates and the source rectangle in texture coordinates.
constexpr char kBlitSource[] = R"(#include <metal_stdlib>
using namespace metal;

struct BlitOut {
  float4 position [[position]];
  float2 uv [[user(uv)]];
};

vertex BlitOut d3d9_blit_vs(uint vid [[vertex_id]], constant float4 *c [[buffer(0)]]) {
  const uint2 corners[6] = {uint2(0, 0), uint2(1, 0), uint2(0, 1), uint2(1, 0), uint2(1, 1), uint2(0, 1)};
  uint2 k = corners[vid];
  BlitOut out;
  out.position = float4(k.x ? c[0].z : c[0].x, k.y ? c[0].w : c[0].y, 0.0, 1.0);
  out.uv = float2(k.x ? c[1].z : c[1].x, k.y ? c[1].w : c[1].y);
  return out;
}

fragment float4 d3d9_blit_nearest_ps(BlitOut in [[stage_in]], texture2d<float> t [[texture(0)]]) {
  constexpr sampler s(coord::normalized, filter::nearest, address::clamp_to_edge);
  return t.sample(s, in.uv);
}

fragment float4 d3d9_blit_linear_ps(BlitOut in [[stage_in]], texture2d<float> t [[texture(0)]]) {
  constexpr sampler s(coord::normalized, filter::linear, address::clamp_to_edge);
  return t.sample(s, in.uv);
}
)";

std::string
ErrorText(WMT::Reference<WMT::Error> &error) {
  return error ? error.description().getUTF8String() : std::string("unknown error");
}

} // namespace

WMT::Reference<WMT::Library>
D3D9PipelineCache::newLibrary(std::string_view source, WMT::Reference<WMT::Error> &error) {
  D3D9Trace::Step step(trace_, "pipeline cache", "compile shader library");
  return device_.newLibraryWithSource(source, error);
}

const D3D9PipelineCache::Functions *
D3D9PipelineCache::compile(const D3D9FFKey &key) {
  auto it = functions_.find(key);
  if (it != functions_.end())
    return it->second.vertex ? &it->second : nullptr;

  auto source = D3D9GenerateFFShader(key);
  WMT::Reference<WMT::Error> error;
  auto library = newLibrary(source, error);
  Functions functions;
  if (library) {
    functions.vertex = library.newFunction("d3d9_ff_vs");
    functions.fragment = library.newFunction("d3d9_ff_ps");
  }
  if (!functions.vertex || !functions.fragment) {
    ERR("d3d9: fixed-function shader failed to compile: ", ErrorText(error), "\n", source);
    functions = {};
  }
  auto &stored = functions_[key] = std::move(functions);
  return stored.vertex ? &stored : nullptr;
}

WMT::Reference<WMT::Function>
D3D9PipelineCache::compileFunction(const std::string &source, const char *name, const char *what) {
  WMT::Reference<WMT::Error> error;
  auto library = newLibrary(source, error);
  WMT::Reference<WMT::Function> function;
  if (library)
    function = library.newFunction(name);
  if (!function)
    ERR("d3d9: ", what, " failed to compile: ", ErrorText(error), "\n", source);
  return function;
}

WMT::Function
D3D9PipelineCache::fixedFunctionVertex(const D3D9FFKey &ff) {
  auto functions = compile(ff);
  return functions ? WMT::Function(functions->vertex) : WMT::Function();
}

WMT::Function
D3D9PipelineCache::fixedFunctionFragment(const D3D9FFKey &ff) {
  auto functions = compile(ff);
  return functions ? WMT::Function(functions->fragment) : WMT::Function();
}

WMT::Function
D3D9PipelineCache::vertexShader(const MTLD3D9VertexShader &vs, const D3D9VSKey &key) {
  VSFunctionKey k = {};
  k.shader = vs.id();
  k.key = key;
  auto it = vs_functions_.find(k);
  if (it != vs_functions_.end())
    return it->second;
  WMT::Reference<WMT::Function> function;
  auto source = D3D9VertexShaderMSL(vs.program(), key);
  if (!source.empty())
    function = compileFunction(source, "d3d9_vs", "vertex shader");
  WMT::Function result = function;
  vs_functions_[k] = std::move(function);
  return result;
}

WMT::Function
D3D9PipelineCache::pixelShader(const MTLD3D9PixelShader &ps, const D3D9PSKey &key) {
  PSFunctionKey k = {};
  k.shader = ps.id();
  k.key = key;
  auto it = ps_functions_.find(k);
  if (it != ps_functions_.end())
    return it->second;
  WMT::Reference<WMT::Function> function;
  auto source = D3D9PixelShaderMSL(ps.program(), key);
  if (!source.empty())
    function = compileFunction(source, "d3d9_ps", "pixel shader");
  WMT::Function result = function;
  ps_functions_[k] = std::move(function);
  return result;
}

WMT::RenderPipelineState
D3D9PipelineCache::pipeline(WMT::Function vertex, WMT::Function fragment, const D3D9OutputKey &output) {
  if (!vertex.handle || !fragment.handle)
    return {};
  FunctionPipelineKey key = {vertex.handle, fragment.handle, output};
  auto it = function_pipelines_.find(key);
  if (it != function_pipelines_.end())
    return it->second;
  auto pso = build(vertex, fragment, output, "shader");
  WMT::RenderPipelineState result = pso;
  function_pipelines_[key] = std::move(pso);
  return result;
}

WMT::Reference<WMT::RenderPipelineState>
D3D9PipelineCache::build(
    WMT::Function vertex, WMT::Function fragment, const D3D9OutputKey &output, const char *what
) {
  WMTRenderPipelineInfo info;
  WMT::InitializeRenderPipelineInfo(info);
  info.vertex_function = vertex;
  info.fragment_function = fragment;
  auto &color = info.colors[0];
  color.pixel_format = output.color_format;
  color.blending_enabled = output.blend_enable;
  color.src_rgb_blend_factor = output.src_rgb;
  color.dst_rgb_blend_factor = output.dst_rgb;
  color.rgb_blend_operation = output.op_rgb;
  color.src_alpha_blend_factor = output.src_alpha;
  color.dst_alpha_blend_factor = output.dst_alpha;
  color.alpha_blend_operation = output.op_alpha;
  color.write_mask = output.write_mask;
  info.depth_pixel_format = output.depth_format;
  info.stencil_pixel_format = output.stencil_format;
  info.raster_sample_count = 1;
  info.input_primitive_topology = WMTPrimitiveTopologyClassUnspecified;

  WMT::Reference<WMT::Error> error;
  D3D9Trace::Step step(trace_, "pipeline cache", "build render pipeline");
  auto pso = device_.newRenderPipelineState(info, error);
  if (!pso) {
    ERR("d3d9: failed to create the ", what, " pipeline: ", ErrorText(error));
    return {};
  }
  return pso;
}

WMT::RenderPipelineState
D3D9PipelineCache::fixedFunction(const D3D9FFKey &ff, const D3D9OutputKey &output) {
  PipelineKey key = {ff, output};
  auto it = pipelines_.find(key);
  if (it != pipelines_.end())
    return it->second;
  WMT::Reference<WMT::RenderPipelineState> pso;
  if (auto functions = compile(ff))
    pso = build(functions->vertex, functions->fragment, output, "fixed-function");
  WMT::RenderPipelineState result = pso;
  pipelines_[key] = std::move(pso);
  return result;
}

WMT::RenderPipelineState
D3D9PipelineCache::clear(const D3D9OutputKey &output) {
  auto it = clear_pipelines_.find(output);
  if (it != clear_pipelines_.end())
    return it->second;
  if (!clear_functions_.vertex) {
    WMT::Reference<WMT::Error> error;
    auto library = newLibrary(kClearSource, error);
    if (library) {
      clear_functions_.vertex = library.newFunction("d3d9_clear_vs");
      clear_functions_.fragment = library.newFunction("d3d9_clear_ps");
    }
    if (!clear_functions_.vertex || !clear_functions_.fragment) {
      ERR("d3d9: clear shader failed to compile: ", ErrorText(error));
      return {};
    }
  }
  auto pso = build(clear_functions_.vertex, clear_functions_.fragment, output, "clear");
  WMT::RenderPipelineState result = pso;
  clear_pipelines_[output] = std::move(pso);
  return result;
}

WMT::RenderPipelineState
D3D9PipelineCache::blit(const D3D9OutputKey &output, bool linear) {
  auto &cache = blit_pipelines_[linear];
  auto it = cache.find(output);
  if (it != cache.end())
    return it->second;
  if (!blit_vertex_) {
    WMT::Reference<WMT::Error> error;
    auto library = newLibrary(kBlitSource, error);
    if (library) {
      blit_vertex_ = library.newFunction("d3d9_blit_vs");
      blit_fragment_[0] = library.newFunction("d3d9_blit_nearest_ps");
      blit_fragment_[1] = library.newFunction("d3d9_blit_linear_ps");
    }
    if (!blit_vertex_ || !blit_fragment_[0] || !blit_fragment_[1]) {
      ERR("d3d9: blit shader failed to compile: ", ErrorText(error));
      blit_vertex_ = {};
      return {};
    }
  }
  auto pso = build(blit_vertex_, blit_fragment_[linear], output, "blit");
  WMT::RenderPipelineState result = pso;
  cache[output] = std::move(pso);
  return result;
}

WMT::DepthStencilState
D3D9PipelineCache::depthStencil(const WMTDepthStencilInfo &info) {
  DepthStencilKey key = {info};
  auto it = depth_stencil_.find(key);
  if (it != depth_stencil_.end())
    return it->second;
  D3D9Trace::Step step(trace_, "pipeline cache", "build depth-stencil state");
  auto state = device_.newDepthStencilState(info);
  WMT::DepthStencilState result = state;
  depth_stencil_[key] = std::move(state);
  return result;
}

} // namespace dxmt

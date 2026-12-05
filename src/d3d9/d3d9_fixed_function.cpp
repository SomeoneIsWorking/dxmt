#include "d3d9_fixed_function.hpp"
#include "log/log.hpp"

#include "d3d9_ff_pretransformed.h"

namespace dxmt {

D3D9FixedFunction::D3D9FixedFunction(WMT::Device device) : device_(device) {
  WMT::Reference<WMT::Error> error;
  library_ = device.newLibrary(d3d9_ff_pretransformed, d3d9_ff_pretransformed_len, error);
  if (error || !library_) {
    ERR("d3d9: failed to load the fixed-function library: ",
        error ? error.description().getUTF8String() : std::string("unknown error"));
    return;
  }
  vs_ = library_.newFunction("d3d9_ff_pretransformed_vs");
  ps_ = library_.newFunction("d3d9_ff_pretransformed_ps");
}

WMT::RenderPipelineState
D3D9FixedFunction::pretransformedPipeline(WMTPixelFormat color_format) {
  if (pso_ && pso_format_ == color_format)
    return pso_;
  if (!vs_ || !ps_)
    return {};

  WMTRenderPipelineInfo info;
  WMT::InitializeRenderPipelineInfo(info);
  info.vertex_function = vs_;
  info.fragment_function = ps_;
  info.colors[0].pixel_format = color_format;
  info.input_primitive_topology = WMTPrimitiveTopologyClassUnspecified;

  WMT::Reference<WMT::Error> error;
  pso_ = device_.newRenderPipelineState(info, error);
  if (error || !pso_) {
    ERR("d3d9: failed to create the pre-transformed pipeline: ",
        error ? error.description().getUTF8String() : std::string("unknown error"));
    pso_ = {};
    return {};
  }
  pso_format_ = color_format;
  return pso_;
}

} // namespace dxmt

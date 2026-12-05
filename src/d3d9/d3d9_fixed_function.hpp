#pragma once

/*
 * Fixed-function vertex and pixel processing.
 *
 * This is where the fixed-function emulator goes: later milestones bring in
 * Microsoft D3D9On12's fixed-function emulation (generated shaders that reach
 * Metal through airconv). For milestone 1 it holds one hand-written Metal
 * pipeline for pre-transformed, untextured vertices
 * (D3DFVF_XYZRHW | D3DFVF_DIFFUSE): position goes from screen space to clip
 * space, the diffuse color is passed through.
 */

#include "Metal.hpp"
#include "d3d9.h"
#include <cstdint>

namespace dxmt {

/* Buffer slots used by the pre-transformed pipeline. They sit at the top of
   the Metal buffer table, clear of the slots the encoder binds for airconv
   shaders (0-7). */
constexpr uint8_t kD3D9FFVertexDataIndex = 30;
constexpr uint8_t kD3D9FFParamsIndex = 29;

struct D3D9FFPretransformedParams {
  float render_target_width;
  float render_target_height;
  uint32_t stride;
  uint32_t padding;
};

class D3D9FixedFunction {
public:
  D3D9FixedFunction(WMT::Device device);

  /* true if the current FVF is one milestone 1 can draw */
  static bool
  supportsFVF(DWORD fvf) {
    return fvf == (D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
  }

  /* render pipeline for a pre-transformed draw into one color attachment of
     the given format, or null if it can't be built */
  WMT::RenderPipelineState pretransformedPipeline(WMTPixelFormat color_format);

private:
  WMT::Device device_;
  WMT::Reference<WMT::Library> library_;
  WMT::Reference<WMT::Function> vs_;
  WMT::Reference<WMT::Function> ps_;
  WMTPixelFormat pso_format_ = WMTPixelFormatInvalid;
  WMT::Reference<WMT::RenderPipelineState> pso_;
};

} // namespace dxmt

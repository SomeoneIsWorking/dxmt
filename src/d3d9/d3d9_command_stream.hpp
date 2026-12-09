#pragma once

#include "d3d9.h"
#include "dxmt_buffer.hpp"
#include "dxmt_command_queue.hpp"
#include "dxmt_context.hpp"
#include "dxmt_texture.hpp"
#include "d3d9_trace.hpp"
#include <cstdint>
#include <functional>
#include <utility>

namespace dxmt {

// The attachments of a render pass: one color target and an optional depth-stencil target.
struct D3D9RenderTargets {
  Rc<Texture> color;
  TextureViewKey color_view;
  Rc<Texture> depth;
  TextureViewKey depth_view;
  // bit 0: the depth target has depth, bit 1: it has stencil
  uint8_t depth_planes = 0;

  bool
  operator==(const D3D9RenderTargets &other) const {
    return color.ptr() == other.color.ptr() && color_view.impl_ == other.color_view.impl_ &&
           depth.ptr() == other.depth.ptr() && depth_view.impl_ == other.depth_view.impl_ &&
           depth_planes == other.depth_planes;
  }
};

// Puts the device's GPU work into DXMT's command chunks in API order. Draws on the same render
// targets share one Metal render pass; anything else ends it first.
class D3D9CommandStream {
public:
  D3D9CommandStream(WMT::Device device, CommandQueue &queue, D3D9Trace &trace) :
      device_(device),
      queue_(queue),
      trace_(trace) {}

  template <typename F>
  void
  emit(F &&f) {
    queue_.CurrentChunk()->emitcc(std::forward<F>(f));
  }

  // Opens a render pass on `targets`, or keeps the open one if it has the same targets.
  void beginRender(const D3D9RenderTargets &targets);

  // Ends the open render pass, if any. Work that is not a draw calls this first.
  void endPass();

  // Copies `size` bytes into staging memory the GPU reads later in command order.
  std::pair<WMT::Buffer, uint64_t> stage(const void *data, size_t size, size_t alignment);

  // Ends the pass and hands the current chunk to the GPU.
  void commit();

  // Waits until the GPU has run the command chunk with this sequence id, committing it first if
  // it is still being recorded. The wait counts in the frame's statistics, and in the trace
  // under `reason`.
  void waitFor(uint64_t seq, const char *reason);

  // Commits and waits until the GPU has run everything recorded so far.
  void waitIdle(const char *reason);

  // Copies a region of one texture level into CPU memory, waits for it, and calls
  // use(rows, bytes_per_row). Fails when the read-back memory isn't CPU visible.
  HRESULT readTexture(
      const Rc<Texture> &texture, uint32_t level, uint32_t slice, uint32_t x, uint32_t y, uint32_t z, uint32_t width,
      uint32_t height, uint32_t bytes_per_row, uint32_t rows,
      const std::function<void(const uint8_t *rows, uint32_t bytes_per_row)> &use
  );

  CommandQueue &
  queue() {
    return queue_;
  }

private:
  WMT::Device device_;
  CommandQueue &queue_;
  D3D9Trace &trace_;
  Rc<Buffer> readback_;
  Rc<BufferAllocation> readback_allocation_;
  bool render_open_ = false;
  D3D9RenderTargets targets_;
};

} // namespace dxmt

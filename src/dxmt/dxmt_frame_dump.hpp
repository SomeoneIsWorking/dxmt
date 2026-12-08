#pragma once
#include "Metal.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace dxmt {

// Frame probe: with DXMT_FRAME_DUMP=<folder> the drawable each present shows is saved as
// <folder>/frame-<pid>-<n>.ppm on the first present and every DXMT_FRAME_DUMP_EVERY (default 60).
class FrameDump {
public:
  FrameDump();
  ~FrameDump();

  // Copies `image` into a CPU-visible buffer at the end of `cmdbuf` when this present is one to keep.
  void capture(WMT::Device device, WMT::CommandBuffer cmdbuf, WMT::Texture image);
  // Writes every capture whose command buffer has completed; with `wait`, waits for the rest first.
  void collect(bool wait);

private:
  struct Pending {
    WMT::Reference<WMT::CommandBuffer> cmdbuf;
    WMT::Reference<WMT::Buffer> buffer;
    void *memory;
    uint32_t width, height, bytes_per_row, frame;
    WMTPixelFormat format;
  };

  void write(const Pending &pending);

  std::string folder_;
  uint32_t every_ = 60;
  uint32_t frame_ = 0;
  std::vector<Pending> pending_;
};

} // namespace dxmt

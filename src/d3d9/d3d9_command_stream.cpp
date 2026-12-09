#include "d3d9_command_stream.hpp"
#include "dxmt_buffer.hpp"
#include "log/log.hpp"
#include <memory>
#include <optional>

namespace dxmt {

void
D3D9CommandStream::beginRender(const D3D9RenderTargets &targets) {
  if (render_open_ && targets_ == targets)
    return;
  endPass();
  targets_ = targets;
  render_open_ = true;
  emit([targets](ArgumentEncodingContext &ctx) {
    auto &info = *ctx.startRenderPass(targets.depth_planes, 0, targets.color ? 1 : 0, 0);
    if (targets.color) {
      auto &color = info.colors[0];
      color.attachment =
          ctx.access<PipelineStage::Pixel>(targets.color, targets.color_view, ResourceAccess::ReadWrite);
      color.depth_plane = 0;
      color.load_action = WMTLoadActionLoad;
      color.store_action = WMTStoreActionStore;
      info.tile_barrier_pso_key.color_formats[0] = targets.color->pixelFormat(targets.color_view);
    }
    if (targets.depth_planes & 1) {
      auto &depth = info.depth;
      depth.attachment = ctx.access<PipelineStage::Pixel>(targets.depth, targets.depth_view, ResourceAccess::ReadWrite);
      depth.load_action = WMTLoadActionLoad;
      depth.store_action = WMTStoreActionStore;
    }
    if (targets.depth_planes & 2) {
      auto &stencil = info.stencil;
      stencil.attachment =
          ctx.access<PipelineStage::Pixel>(targets.depth, targets.depth_view, ResourceAccess::ReadWrite);
      stencil.load_action = WMTLoadActionLoad;
      stencil.store_action = WMTStoreActionStore;
    }
    auto &sized = targets.color ? targets.color : targets.depth;
    auto &sized_view = targets.color ? targets.color_view : targets.depth_view;
    info.render_target_width = sized->width(sized_view);
    info.render_target_height = sized->height(sized_view);
    info.render_target_array_length = 0;
    info.default_raster_sample_count = 1;
    info.tile_barrier_pso_key.raster_sample_count = 1;
  });
}

void
D3D9CommandStream::endPass() {
  if (!render_open_)
    return;
  render_open_ = false;
  targets_ = {};
  emit([](ArgumentEncodingContext &ctx) { ctx.endPass(); });
}

std::pair<WMT::Buffer, uint64_t>
D3D9CommandStream::stage(const void *data, size_t size, size_t alignment) {
  auto [buffer, offset] = queue_.AllocateStagingBuffer(size, alignment);
  buffer.updateContents(offset, data, size);
  return {buffer, offset};
}

void
D3D9CommandStream::commit() {
  endPass();
  D3D9Trace::Step step(trace_, "command stream", "commit");
  queue_.CommitCurrentChunk();
}

void
D3D9CommandStream::waitFor(uint64_t seq, const char *reason) {
  if (seq <= queue_.CoherentSeqId())
    return;
  if (seq >= queue_.CurrentSeqId())
    commit();
  {
    D3D9Trace::Step step(trace_, "GPU wait", reason);
    auto start = clock::now();
    queue_.WaitCPUFence(seq);
    auto &statistics = queue_.CurrentFrameStatistics();
    statistics.sync_count++;
    statistics.sync_interval += clock::now() - start;
  }
  if (auto stages = queue_.FinishedStages(seq))
    trace_.waitedChunk(reason, *stages);
}

void
D3D9CommandStream::waitIdle(const char *reason) {
  waitFor(queue_.CurrentSeqId(), reason);
}

HRESULT
D3D9CommandStream::readTexture(
    const Rc<Texture> &texture, uint32_t level, uint32_t slice, uint32_t x, uint32_t y, uint32_t z, uint32_t width,
    uint32_t height, uint32_t bytes_per_row, uint32_t rows,
    const std::function<void(const uint8_t *rows, uint32_t bytes_per_row)> &use
) {
  uint32_t bytes_total = bytes_per_row * rows;
  std::optional<D3D9Trace::Step> step(std::in_place, trace_, "readTexture", "allocate");
  // One read-back buffer serves every read: each read waits for the GPU before the next is recorded.
  if (!readback_ || readback_->length() < bytes_total) {
    readback_ = new Buffer(bytes_total, device_);
    Flags<BufferAllocationFlag> flags;
#ifdef __i386__
    flags.set(BufferAllocationFlag::CpuPlaced);
#endif
    readback_allocation_ = readback_->allocate(flags);
    auto _ = readback_->rename(Rc(readback_allocation_));
  }
  auto readback = readback_;
  auto allocation = readback_allocation_;
  step.emplace(trace_, "readTexture", "encode");

  endPass();
  emit([texture, readback, level, slice, x, y, z, width, height, bytes_per_row,
        bytes_total](ArgumentEncodingContext &ctx) {
    ctx.startBlitPass();
    auto src = ctx.access(texture, level, slice, ResourceAccess::Read);
    auto [dst_allocation, dst_offset] = ctx.access(readback, 0, bytes_total, ResourceAccess::Write);
    auto &cmd = ctx.encodeBlitCommand<wmtcmd_blit_copy_from_texture_to_buffer>();
    cmd.type = WMTBlitCommandCopyFromTextureToBuffer;
    cmd.src = src;
    cmd.slice = slice;
    cmd.level = level;
    cmd.origin = {x, y, z};
    cmd.size = {width, height, 1};
    cmd.dst = dst_allocation->buffer();
    cmd.offset = dst_offset;
    cmd.bytes_per_row = bytes_per_row;
    cmd.bytes_per_image = bytes_total;
    ctx.endPass();
  });
  step.emplace(trace_, "readTexture", "wait");
  waitIdle("read-back");
  step.emplace(trace_, "readTexture", "copy");

  auto mapped = reinterpret_cast<const uint8_t *>(allocation->mappedMemory(0));
  if (!mapped) {
    ERR("d3d9: read-back buffer isn't CPU visible");
    return D3DERR_DRIVERINTERNALERROR;
  }
  use(mapped, bytes_per_row);
  return D3D_OK;
}

} // namespace dxmt

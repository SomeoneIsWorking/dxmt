#include "d3d9_trace.hpp"
#include <algorithm>
#include <vector>

namespace dxmt {

thread_local uint32_t D3D9Trace::depth_ = 0;

static double
Milliseconds(clock::duration time) {
  return std::chrono::duration<double, std::milli>(time).count();
}

static std::string
Fixed(double value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.1f", value);
  return text;
}

D3D9Trace::Call::Call(D3D9Trace *trace, const char *iface, const char *method, uint32_t detail) :
    trace_(depth_ == 0 ? trace : nullptr),
    iface_(iface),
    method_(method),
    detail_(detail) {
  depth_++;
  if (trace_)
    start_ = clock::now();
}

D3D9Trace::Call::~Call() {
  depth_--;
  if (trace_)
    trace_->count({iface_, method_, detail_}, clock::now() - start_);
}

D3D9Trace::Step::Step(D3D9Trace &trace, const char *owner, const char *step) :
    trace_(on() ? &trace : nullptr),
    owner_(owner),
    step_(step) {
  if (trace_)
    start_ = clock::now();
}

D3D9Trace::Step::~Step() {
  if (trace_)
    trace_->count({owner_, step_, 0, true}, clock::now() - start_);
}

void
D3D9Trace::Span::end(D3D9Trace &trace, const char *owner, const char *span) {
  if (on() && start_ != clock::time_point{})
    trace.count({owner, span, 0, true}, clock::now() - start_);
  start_ = {};
}

void
D3D9Trace::count(const Key &key, clock::duration time) {
  std::lock_guard lock(mutex_);
  auto &total = totals_[key];
  total.calls++;
  total.time += time;
  flushIfDue(clock::now());
}

void
D3D9Trace::present(const FrameStatistics &frame, const FrameStatistics *finished) {
  if (!on())
    return;
  std::lock_guard lock(mutex_);
  presents_++;
  command_buffers_ += frame.command_buffer_count;
  syncs_ += frame.sync_count;
  sync_time_ += frame.sync_interval;
  commit_wait_ += frame.commit_interval;
  latency_wait_ += frame.present_latency_interval;
  if (finished)
    drawable_wait_ += finished->drawable_blocking_interval;
  flushIfDue(clock::now());
}

void
D3D9Trace::flushIfDue(clock::time_point now) {
  auto window = now - window_start_;
  if (window < std::chrono::seconds(1))
    return;
  // Totals per present; a window without one shows its totals.
  double per = presents_ ? double(presents_) : 1.0;
  clock::duration in_d3d9{};
  for (auto &[key, total] : totals_) {
    if (!key.step)
      in_d3d9 += total.time;
  }
  TRACE(
      "d3d9: ", presents_, " presents in ", Fixed(Milliseconds(window)), " ms; ",
      presents_ ? "per present: " : "in all: ", Fixed(Milliseconds(in_d3d9) / per), " ms in d3d9, ",
      Fixed(command_buffers_ / per), " command buffers, ", Fixed(syncs_ / per), " GPU waits taking ",
      Fixed(Milliseconds(sync_time_) / per), " ms, ", Fixed(Milliseconds(commit_wait_) / per),
      " ms waiting for a command buffer, ", Fixed(Milliseconds(latency_wait_) / per),
      " ms waiting on frame latency; the encode thread waited ", Fixed(Milliseconds(drawable_wait_) / per),
      " ms for a drawable; images hold ", Fixed(cpu_copy_bytes_.load() / 1048576.0), " MB of CPU copies"
  );
  std::vector<std::pair<Key, Total>> sorted(totals_.begin(), totals_.end());
  std::sort(sorted.begin(), sorted.end(), [](auto &a, auto &b) { return a.second.time > b.second.time; });
  for (auto &[key, total] : sorted) {
    char flags[24] = "";
    if (key.detail)
      std::snprintf(flags, sizeof(flags), " flags 0x%x", key.detail);
    TRACE(
        "d3d9:   ", key.step ? "step " : "", key.iface, "::", key.method, flags, ": ", Fixed(total.calls / per), " calls, ", Fixed(Milliseconds(total.time) / per),
        " ms"
    );
  }
  totals_.clear();
  window_start_ = now;
  presents_ = 0;
  command_buffers_ = 0;
  syncs_ = 0;
  sync_time_ = {};
  commit_wait_ = {};
  latency_wait_ = {};
  drawable_wait_ = {};
}

} // namespace dxmt

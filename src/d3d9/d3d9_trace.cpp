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
D3D9Trace::countLocked(const Key &key, clock::duration time) {
  auto &total = totals_[key];
  total.calls++;
  total.time += time;
}

void
D3D9Trace::count(const Key &key, clock::duration time) {
  std::lock_guard lock(mutex_);
  countLocked(key, time);
  flushIfDue(clock::now());
}

void
D3D9Trace::waitedChunk(const char *reason, const ChunkStages &stages) {
  std::lock_guard lock(mutex_);
  countLocked({reason, "chunk queued for encoding", 0, true}, stages.queued);
  countLocked({reason, "chunk encoding", 0, true}, stages.encode);
  countLocked({reason, "chunk encoding: waiting for a drawable", 0, true}, stages.drawable);
  countLocked({reason, "chunk committed until complete", 0, true}, stages.completion);
  countLocked({reason, "chunk on the GPU", 0, true}, stages.gpu);
  countLocked({reason, "chunk status checks", 0, true}, stages.checks);
  countLocked({reason, "chunk reset", 0, true}, stages.reset);
  flushIfDue(clock::now());
}

static std::string
StagesText(const ChunkStages &stages, double per) {
  auto ms = [&](clock::duration time) { return Fixed(Milliseconds(time) / per); };
  return "queued " + ms(stages.queued) + ", encoding " + ms(stages.encode) + " (waiting for a drawable " +
         ms(stages.drawable) + "), committed until complete " + ms(stages.completion) + " (GPU " + ms(stages.gpu) +
         "), status checks " + ms(stages.checks) + ", reset " + ms(stages.reset) + " ms";
}

void
D3D9Trace::logChunkStages(double window_ms) {
  auto totals = queue_.TakeStageTotals();
  if (!totals.chunks)
    return;
  TRACE(
      "d3d9: ", totals.chunks, " command chunks finished; encode thread busy ",
      Fixed(100.0 * Milliseconds(totals.sum.encode) / window_ms), "%, GPU busy ",
      Fixed(100.0 * Milliseconds(totals.sum.gpu) / window_ms), "%"
  );
  TRACE("d3d9:   chunk average: ", StagesText(totals.sum, totals.chunks));
  TRACE("d3d9:   stage maximum: ", StagesText(totals.max, 1.0));
  TRACE("d3d9:   slowest chunk: ", StagesText(totals.slowest, 1.0));
}

void
D3D9Trace::present() {
  if (!on())
    return;
  std::lock_guard lock(mutex_);
  presents_++;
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
      presents_ ? "per present: " : "in all: ", Fixed(Milliseconds(in_d3d9) / per), " ms in d3d9; images hold ",
      Fixed(cpu_copy_bytes_.load() / 1048576.0), " MB of CPU copies"
  );
  logChunkStages(Milliseconds(window));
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
}

} // namespace dxmt

#pragma once

#include "d3d9.h"
#include "dxmt_command_queue.hpp"
#include "dxmt_statistics.hpp"
#include "log/log.hpp"
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>

namespace dxmt {

/*
 * What the app asks of d3d9 and where the time goes. Every COM method runs through D3D9Logged: a
 * failure is always logged. With DXMT_LOG_LEVEL=trace the calls the app makes (not d3d9's calls
 * into itself) are counted and timed per method, locks per flag set; costly steps inside d3d9
 * (read-backs, GPU waits by their reason, allocations) and the app's time inside a lock are
 * timed by name. A GPU wait also counts the stages of the chunk it waited for under its reason.
 * About once a second the totals per present are logged with the memory held in CPU copies and
 * the stages of every command chunk finished in that second. Every wait is a step timed when it
 * happens, so it counts in the second it ends in.
 */
class D3D9Trace {
public:
  explicit D3D9Trace(CommandQueue &queue) : queue_(queue) {}

  static bool
  on() {
    return Logger::logLevel() <= LogLevel::Trace;
  }

  // An app call: counted and timed when it isn't nested in another one on its thread.
  class Call {
  public:
    Call(D3D9Trace *trace, const char *iface, const char *method, uint32_t detail);
    ~Call();

  private:
    D3D9Trace *trace_;
    const char *iface_;
    const char *method_;
    uint32_t detail_;
    clock::time_point start_;
  };

  // A costly step inside d3d9 (a read-back's wait): timed whether or not an app call encloses it.
  class Step {
  public:
    Step(D3D9Trace &trace, const char *owner, const char *step);
    ~Step();

  private:
    D3D9Trace *trace_;
    const char *owner_;
    const char *step_;
    clock::time_point start_;
  };

  // The stages of a chunk a GPU wait for `reason` waited for.
  void waitedChunk(const char *reason, const ChunkStages &stages);

  // Bytes of CPU copies of images allocated (positive) or freed (negative); counted always.
  void
  cpuCopies(int64_t bytes) {
    cpu_copy_bytes_ += bytes;
  }

  // The time the app spends between two of its calls, such as writing into a lock: started by
  // one call, ended by the other, then counted as a step.
  class Span {
  public:
    void
    start() {
      if (on())
        start_ = clock::now();
    }

    void end(D3D9Trace &trace, const char *owner, const char *span);

  private:
    clock::time_point start_{};
  };

  // Counts a present and logs the window's totals when they are due.
  void present();

private:
  struct Key {
    const char *iface;
    const char *method;
    uint32_t detail;
    // a step inside d3d9, which a call's time already holds
    bool step = false;

    bool
    operator<(const Key &other) const {
      return std::tie(step, iface, method, detail) < std::tie(other.step, other.iface, other.method, other.detail);
    }
  };

  struct Total {
    uint64_t calls = 0;
    clock::duration time{};
  };

  void count(const Key &key, clock::duration time);
  // Counts a step without flushing; the mutex is held.
  void countLocked(const Key &key, clock::duration time);
  // Logs and clears the stages of the chunks finished in the window; the mutex is held.
  void logChunkStages(double window_ms);
  // Logs and clears the window if a second has passed; the mutex is held.
  void flushIfDue(clock::time_point now);

  static thread_local uint32_t depth_;

  CommandQueue &queue_;
  std::mutex mutex_;
  std::map<Key, Total> totals_;
  clock::time_point window_start_ = clock::now();
  uint32_t presents_ = 0;
  std::atomic<int64_t> cpu_copy_bytes_ = 0;
};

inline std::string
D3D9HResult(HRESULT hr) {
  char text[16];
  std::snprintf(text, sizeof(text), "0x%08lx", static_cast<unsigned long>(hr));
  return text;
}

// The name a templated resource class logs under.
template <typename Interface> inline constexpr const char *D3D9InterfaceName = nullptr;
template <> inline constexpr const char *D3D9InterfaceName<IDirect3DVertexBuffer9> = "IDirect3DVertexBuffer9";
template <> inline constexpr const char *D3D9InterfaceName<IDirect3DIndexBuffer9> = "IDirect3DIndexBuffer9";
template <> inline constexpr const char *D3D9InterfaceName<IDirect3DTexture9> = "IDirect3DTexture9";
template <> inline constexpr const char *D3D9InterfaceName<IDirect3DCubeTexture9> = "IDirect3DCubeTexture9";
template <> inline constexpr const char *D3D9InterfaceName<IDirect3DVolumeTexture9> = "IDirect3DVolumeTexture9";

// Runs a COM method's body. `trace` is null where there is no device (IDirect3D9); `detail`
// splits a method's counts (a lock's flags), 0 elsewhere.
template <typename Body>
auto
D3D9Logged(D3D9Trace *trace, const char *iface, const char *method, uint32_t detail, const void *self, Body &&body) {
  std::optional<D3D9Trace::Call> call;
  if (trace && D3D9Trace::on())
    call.emplace(trace, iface, method, detail);
  if constexpr (std::is_same_v<std::invoke_result_t<Body>, HRESULT>) {
    HRESULT hr = body();
    if (FAILED(hr))
      WARN("d3d9: ", iface, "::", method, " ", self, " -> ", D3D9HResult(hr));
    return hr;
  } else {
    return body();
  }
}

} // namespace dxmt

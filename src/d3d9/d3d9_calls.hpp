#pragma once

#include "d3d9_trace.hpp"
#include "thread.hpp"
#include <mutex>
#include <optional>
#include <type_traits>

namespace dxmt {

// What every COM method of a device and its objects passes through: the device's trace, and the
// lock that makes calls from several threads take turns if it was created with
// D3DCREATE_MULTITHREADED.
class D3D9Calls {
public:
  using Lock = std::unique_lock<dxmt::recursive_mutex>;

  D3D9Calls(D3D9Trace &trace, bool multithreaded) : trace_(trace), multithreaded_(multithreaded) {}

  Lock
  lock() {
    return multithreaded_ ? Lock(mutex_) : Lock();
  }

  D3D9Trace &
  trace() {
    return trace_;
  }

private:
  D3D9Trace &trace_;
  bool multithreaded_;
  dxmt::recursive_mutex mutex_;
};

// Runs a COM method's body. `calls` is null where there is no device (IDirect3D9); `detail`
// splits a method's counts (a lock's flags), 0 elsewhere.
template <typename Body>
auto
D3D9Method(D3D9Calls *calls, const char *iface, const char *method, uint32_t detail, const void *self, Body &&body) {
  D3D9Calls::Lock lock;
  if (calls)
    lock = calls->lock();
  std::optional<D3D9Trace::Call> call;
  if (calls && D3D9Trace::on())
    call.emplace(&calls->trace(), iface, method, detail);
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

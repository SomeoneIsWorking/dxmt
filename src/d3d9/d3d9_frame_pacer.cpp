#include "d3d9_frame_pacer.hpp"
#include "config/config.hpp"
#include <algorithm>

namespace dxmt {

namespace {

constexpr UINT kUnknownRefresh = 60;
constexpr double kBelowRefresh = 0.998;

UINT refreshesPerFrame(UINT interval) {
  switch (interval) {
  case D3DPRESENT_INTERVAL_IMMEDIATE:
    return Config::getInstance().getOption<bool>("d3d9.paceFrames", true) ? 1
                                                                          : 0;
  case D3DPRESENT_INTERVAL_TWO:
    return 2;
  case D3DPRESENT_INTERVAL_THREE:
    return 3;
  case D3DPRESENT_INTERVAL_FOUR:
    return 4;
  default:
    return 1;
  }
}

} // namespace

D3D9FramePacer::D3D9FramePacer()
    : timer_(CreateWaitableTimerExW(nullptr, nullptr,
                                    CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                    TIMER_ALL_ACCESS)) {}

D3D9FramePacer::~D3D9FramePacer() {
  if (timer_)
    CloseHandle(timer_);
}

void D3D9FramePacer::configure(UINT interval, UINT refresh) {
  // a rate of 1 stands for the display's default
  double rate = (refresh > 1 ? refresh : kUnknownRefresh) * kBelowRefresh;
  period_ = std::chrono::duration_cast<clock::duration>(
      std::chrono::duration<double>(refreshesPerFrame(interval) / rate));
  due_ = {};
}

void D3D9FramePacer::wait() {
  if (!active())
    return;
  auto now = clock::now();
  if (due_ > now && timer_) {
    LARGE_INTEGER after;
    after.QuadPart =
        -std::chrono::duration_cast<
             std::chrono::duration<LONGLONG, std::ratio<1, 10000000>>>(due_ -
                                                                       now)
             .count();
    if (SetWaitableTimer(timer_, &after, 0, nullptr, nullptr, FALSE))
      WaitForSingleObject(timer_, INFINITE);
  }
  due_ = std::max(due_, now) + period_;
}

} // namespace dxmt

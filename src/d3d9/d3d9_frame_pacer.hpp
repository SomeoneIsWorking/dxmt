#pragma once

#include "d3d9.h"
#include <chrono>
#include <windows.h>

namespace dxmt {

/*
 * Holds a swap chain's Presents to its display's refresh rate, a hair under it
 * so that finished frames never queue up behind the display and each refresh
 * shows a new one. A game that asks not to wait (D3DPRESENT_INTERVAL_IMMEDIATE)
 * is held too: frames above the refresh rate are never seen and make motion
 * uneven. The option d3d9.paceFrames=False lets those run free.
 */
class D3D9FramePacer {
public:
  D3D9FramePacer();
  ~D3D9FramePacer();
  D3D9FramePacer(const D3D9FramePacer &) = delete;
  D3D9FramePacer &operator=(const D3D9FramePacer &) = delete;

  // Takes the swap chain's interval and its display's refresh rate in Hz (0
  // when unknown).
  void configure(UINT interval, UINT refresh);

  // Presents are held, so the layer follows the display.
  bool active() const { return period_ != clock::duration::zero(); }

  // Waits until the next frame is due. A late frame moves the schedule instead
  // of being caught up.
  void wait();

private:
  using clock = std::chrono::steady_clock;

  HANDLE timer_;
  clock::duration period_{};
  clock::time_point due_{};
};

} // namespace dxmt

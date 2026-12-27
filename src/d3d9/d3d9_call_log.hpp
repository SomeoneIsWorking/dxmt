#pragma once

#include "d3d9_renderer.hpp"
#include "d3d9_state.hpp"
#include "d3d9_surface.hpp"
#include <cstdint>
#include <set>
#include <string>
#include <windows.h>

namespace dxmt {

/*
 * Every draw, clear, copy and texture upload in order, with DXMT_CALL_LOG=<folder>: one text file
 * per second or so of frames, <folder>/calls-<pid>-<first frame>.txt. Frames are numbered as
 * DXMT_FRAME_DUMP numbers them where the program has one device. With DXMT_CALL_LOG_IMAGES=1 the
 * uploaded pixels are kept beside it as image-<frame>-<n>.raw in their D3D9 layout, and each
 * shader drawn with as shader-<pid>-<id>.bin, its D3D9 tokens.
 */
class D3D9CallLog {
public:
  D3D9CallLog();
  ~D3D9CallLog();

  bool
  on() const {
    return !folder_.empty();
  }

  void draw(const D3D9State &state, const D3D9DrawTargets &targets, const D3D9DrawCall &call, HRESULT hr);
  void clear(const D3D9DrawTargets &targets, const std::vector<RECT> &rects, DWORD flags, D3DCOLOR color);
  void copy(const char *method, MTLD3D9Surface *src, const RECT &from, MTLD3D9Surface *dst, const RECT &to);
  void upload(const D3D9Image &image, uint32_t sub, const D3DBOX &box, const uint8_t *rows, uint32_t pitch);
  void swapChain(const D3DPRESENT_PARAMETERS &params, UINT display_refresh);
  void present();

private:
  template <typename Shader, typename Constants>
  void shader(const char *stage, Shader *shader, const Constants &constants);
  void write();

  // The float constants a draw with a shader is logged with.
  static constexpr uint32_t kLoggedConstants = 8;
  static constexpr uint32_t kFramesPerFile = 60;

  std::string folder_;
  std::string text_;
  bool images_ = false;
  uint32_t frame_ = 1;
  uint32_t first_frame_ = 1;
  uint32_t image_ = 0;
  std::set<uint64_t> shaders_;
};

} // namespace dxmt

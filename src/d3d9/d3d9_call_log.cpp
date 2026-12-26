#include "d3d9_call_log.hpp"
#include "log/log.hpp"
#include "util_env.hpp"
#include "util_string.hpp"
#include <algorithm>
#include <cfloat>

namespace dxmt {

namespace {

template <typename... Args>
void
Append(std::string &text, const char *format, Args... args) {
  char part[256];
  int length = std::snprintf(part, sizeof(part), format, args...);
  text.append(part, std::clamp(length, 0, int(sizeof(part)) - 1));
}

void
AppendImage(std::string &text, const char *name, const D3D9Image *image, uint32_t sub) {
  if (!image) {
    Append(text, " %s=none", name);
    return;
  }
  auto &desc = image->desc();
  Append(
      text, " %s=%p.%u:%ux%u:f%u", name, static_cast<const void *>(image), sub, desc.width, desc.height,
      unsigned(desc.format)
  );
}

void
AppendRect(std::string &text, const char *name, const RECT &r) {
  Append(text, " %s=%ld,%ld,%ld,%ld", name, r.left, r.top, r.right, r.bottom);
}

struct Bounds {
  float left = FLT_MAX, top = FLT_MAX, right = -FLT_MAX, bottom = -FLT_MAX;

  void
  add(const float *at) {
    left = std::min(left, at[0]);
    top = std::min(top, at[1]);
    right = std::max(right, at[0]);
    bottom = std::max(bottom, at[1]);
  }
};

UINT
VerticesOf(const D3D9DrawCall &call) {
  switch (call.type) {
  case D3DPT_TRIANGLELIST:
    return call.primitive_count * 3;
  case D3DPT_LINELIST:
    return call.primitive_count * 2;
  case D3DPT_POINTLIST:
    return call.primitive_count;
  case D3DPT_LINESTRIP:
    return call.primitive_count + 1;
  default:
    return call.primitive_count + 2;
  }
}

// The box, first color and texture box of a draw's vertices, where its FVF says where they are.
void
AppendVertices(std::string &text, const D3D9State &state, const D3D9DrawCall &call) {
  const uint8_t *data = static_cast<const uint8_t *>(call.up_vertices);
  UINT stride = call.up_stride;
  auto &stream = state.streams[0];
  if (!data && stream.buffer) {
    stride = stream.stride;
    data = stream.buffer->cpuData() + stream.offset + size_t(call.start_vertex) * stride;
  }
  bool transformed = (state.fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW;
  if (!data || call.indexed || (!transformed && (state.fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ))
    return;
  UINT color = transformed ? 16 : 12;
  color += (state.fvf & D3DFVF_NORMAL) ? 12 : 0;
  UINT uv = color + ((state.fvf & D3DFVF_DIFFUSE) ? 4 : 0) + ((state.fvf & D3DFVF_SPECULAR) ? 4 : 0);
  bool textured = (state.fvf & D3DFVF_TEXCOUNT_MASK) != 0;
  Bounds at, sampled;
  for (UINT i = 0; i < VerticesOf(call); i++) {
    auto vertex = data + size_t(i) * stride;
    at.add(reinterpret_cast<const float *>(vertex));
    if (textured)
      sampled.add(reinterpret_cast<const float *>(vertex + uv));
  }
  Append(text, " at=%.1f,%.1f,%.1f,%.1f", at.left, at.top, at.right, at.bottom);
  if (state.fvf & D3DFVF_DIFFUSE)
    Append(text, " color=%08x", *reinterpret_cast<const uint32_t *>(data + color));
  if (textured)
    Append(text, " uv=%.4f,%.4f,%.4f,%.4f", sampled.left, sampled.top, sampled.right, sampled.bottom);
}

bool
WriteFileAt(const std::string &path, const void *data, size_t size) {
  HANDLE file =
      CreateFileW(env::getDosPath(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    WARN("d3d9: call log: can't create ", path, ", error ", GetLastError());
    return false;
  }
  DWORD written;
  bool all = WriteFile(file, data, DWORD(size), &written, nullptr) && written == size;
  CloseHandle(file);
  return all;
}

} // namespace

D3D9CallLog::D3D9CallLog() :
    folder_(env::getEnvVar("DXMT_CALL_LOG")),
    images_(env::getEnvVar("DXMT_CALL_LOG_IMAGES") == "1") {}

D3D9CallLog::~D3D9CallLog() {
  write();
}

void
D3D9CallLog::draw(const D3D9State &state, const D3D9DrawTargets &targets, const D3D9DrawCall &call, HRESULT hr) {
  if (!on())
    return;
  auto &rs = state.render_states;
  Append(text_, "draw %d x%u", int(call.type), call.primitive_count);
  AppendImage(text_, "to", targets.color->image().ptr(), targets.color->subresource());
  auto texture = state.textures[0].get();
  AppendImage(text_, "tex", texture ? texture->image().ptr() : nullptr, 0);
  AppendVertices(text_, state, call);
  auto &ts = state.texture_stage_states[0];
  Append(
      text_, " blend=%lu,%lu,%lu atest=%lu,%lu,%lu z=%lu,%lu,%lu stencil=%lu write=%lx", rs[D3DRS_ALPHABLENDENABLE],
      rs[D3DRS_SRCBLEND], rs[D3DRS_DESTBLEND], rs[D3DRS_ALPHATESTENABLE], rs[D3DRS_ALPHAFUNC], rs[D3DRS_ALPHAREF],
      rs[D3DRS_ZENABLE], rs[D3DRS_ZWRITEENABLE], rs[D3DRS_ZFUNC], rs[D3DRS_STENCILENABLE], rs[D3DRS_COLORWRITEENABLE]
  );
  Append(
      text_, " stage=%lu,%lu,%lu/%lu,%lu,%lu", ts[D3DTSS_COLOROP], ts[D3DTSS_COLORARG1], ts[D3DTSS_COLORARG2],
      ts[D3DTSS_ALPHAOP], ts[D3DTSS_ALPHAARG1], ts[D3DTSS_ALPHAARG2]
  );
  auto &vp = state.viewport;
  Append(text_, " view=%lu,%lu,%lu,%lu", vp.X, vp.Y, vp.Width, vp.Height);
  if (rs[D3DRS_SCISSORTESTENABLE])
    AppendRect(text_, "scissor", state.scissor);
  Append(
      text_, " fvf=%lx%s%s", state.fvf, state.vertex_shader ? " vs" : "", state.pixel_shader ? " ps" : ""
  );
  if (FAILED(hr))
    Append(text_, " failed=%08lx", hr);
  text_ += '\n';
}

void
D3D9CallLog::clear(const D3D9DrawTargets &targets, const std::vector<RECT> &rects, DWORD flags, D3DCOLOR color) {
  if (!on())
    return;
  Append(text_, "clear flags=%lx color=%08lx", flags, color);
  AppendImage(text_, "to", targets.color->image().ptr(), targets.color->subresource());
  for (auto &rect : rects)
    AppendRect(text_, "rect", rect);
  text_ += '\n';
}

void
D3D9CallLog::copy(const char *method, MTLD3D9Surface *src, const RECT &from, MTLD3D9Surface *dst, const RECT &to) {
  if (!on())
    return;
  text_ += method;
  AppendImage(text_, "from", src->image().ptr(), src->subresource());
  AppendRect(text_, "rect", from);
  AppendImage(text_, "to", dst->image().ptr(), dst->subresource());
  AppendRect(text_, "rect", to);
  text_ += '\n';
}

void
D3D9CallLog::upload(const D3D9Image &image, uint32_t sub, const D3DBOX &box, const uint8_t *rows, uint32_t pitch) {
  if (!on())
    return;
  text_ += "upload";
  AppendImage(text_, "to", &image, sub);
  AppendRect(text_, "rect", {LONG(box.Left), LONG(box.Top), LONG(box.Right), LONG(box.Bottom)});
  if (images_) {
    uint32_t row_bytes = D3D9RowBytes(image.format(), box.Right - box.Left);
    uint32_t row_count = D3D9RowCount(image.format(), box.Bottom - box.Top);
    std::string pixels;
    pixels.reserve(size_t(row_bytes) * row_count);
    for (uint32_t y = 0; y < row_count; y++)
      pixels.append(reinterpret_cast<const char *>(rows + size_t(y) * pitch), row_bytes);
    std::string name = str::format("image-", frame_, "-", ++image_, ".raw");
    if (WriteFileAt(folder_ + "/" + name, pixels.data(), pixels.size()))
      text_ += " pixels=" + name;
  }
  text_ += '\n';
}

void
D3D9CallLog::present() {
  if (!on())
    return;
  Append(text_, "present frame=%u ms=%lu\n", frame_, GetTickCount());
  if (++frame_ - first_frame_ >= kFramesPerFile)
    write();
}

void
D3D9CallLog::write() {
  if (!on() || text_.empty())
    return;
  WriteFileAt(str::format(folder_, "/calls-", GetCurrentProcessId(), "-", first_frame_, ".txt"), text_.data(), text_.size());
  text_.clear();
  first_frame_ = frame_;
}

} // namespace dxmt

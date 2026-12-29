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

// The size of one set of texture coordinates in a vertex of this FVF.
UINT
TexcoordBytes(DWORD fvf, UINT set) {
  static constexpr UINT kFloats[] = {2, 3, 4, 1};
  return kFloats[(fvf >> (16 + set * 2)) & 3] * sizeof(float);
}

// The box, first color and texture boxes of a draw's vertices, where its FVF says where they are.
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
  UINT sets = std::min<UINT>((state.fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT, 8);
  Bounds at, sampled[8];
  for (UINT i = 0; i < VerticesOf(call); i++) {
    auto vertex = data + size_t(i) * stride;
    at.add(reinterpret_cast<const float *>(vertex));
    for (UINT set = 0, offset = uv; set < sets; offset += TexcoordBytes(state.fvf, set++))
      sampled[set].add(reinterpret_cast<const float *>(vertex + offset));
  }
  Append(text, " at=%.1f,%.1f,%.1f,%.1f", at.left, at.top, at.right, at.bottom);
  if (state.fvf & D3DFVF_DIFFUSE)
    Append(text, " color=%08x", *reinterpret_cast<const uint32_t *>(data + color));
  for (UINT set = 0; set < sets; set++) {
    auto &box = sampled[set];
    Append(text, " uv%u=%.4f,%.4f,%.4f,%.4f", set, box.left, box.top, box.right, box.bottom);
  }
}

// Each stream the layout reads: its stride and frequency, or that it has no buffer.
void
AppendStreams(std::string &text, const D3D9State &state) {
  if (!state.declaration.ptr())
    return;
  uint32_t seen = 0;
  for (auto &e : state.declaration->elements()) {
    if (e.Stream >= kD3D9StreamCount || (seen & (1u << e.Stream)))
      continue;
    seen |= 1u << e.Stream;
    auto &stream = state.streams[e.Stream];
    if (stream.buffer)
      Append(text, " stream%u=%u*%x", e.Stream, stream.stride, stream.frequency);
    else
      Append(text, " stream%u=none", e.Stream);
  }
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
  for (uint32_t n = 0; n < 8; n++) {
    auto texture = state.textures[n].get();
    if (n == 0 || texture)
      AppendImage(text_, str::format("tex", n).c_str(), texture ? texture->image().ptr() : nullptr, 0);
  }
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
  Append(text_, " fvf=%lx", state.fvf);
  AppendStreams(text_, state);
  shader("vs", state.vertex_shader.ptr(), state.vs_constants);
  shader("ps", state.pixel_shader.ptr(), state.ps_constants);
  if (FAILED(hr))
    Append(text_, " failed=%08lx", hr);
  text_ += '\n';
}

template <typename Shader, typename Constants>
void
D3D9CallLog::shader(const char *stage, Shader *shader, const Constants &constants) {
  if (!shader)
    return;
  Append(text_, " %s=%llu", stage, static_cast<unsigned long long>(shader->id()));
  for (uint32_t n = 0; n < kLoggedConstants; n++) {
    auto &c = constants.f[n];
    Append(text_, "%s%g,%g,%g,%g", n ? "/" : ":", c[0], c[1], c[2], c[3]);
  }
  if (!images_ || !shaders_.insert(shader->id()).second)
    return;
  UINT size = 0;
  shader->GetFunction(nullptr, &size);
  std::vector<uint8_t> tokens(size);
  shader->GetFunction(tokens.data(), &size);
  WriteFileAt(str::format(folder_, "/shader-", GetCurrentProcessId(), "-", shader->id(), ".bin"), tokens.data(), size);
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
D3D9CallLog::swapChain(const D3DPRESENT_PARAMETERS &params, UINT display_refresh) {
  if (!on())
    return;
  Append(
      text_, "swapchain %ux%u:f%u buffers=%u effect=%u windowed=%d refresh=%u interval=%x display=%uHz\n", params.BackBufferWidth,
      params.BackBufferHeight, unsigned(params.BackBufferFormat), params.BackBufferCount, unsigned(params.SwapEffect),
      params.Windowed, params.FullScreen_RefreshRateInHz, params.PresentationInterval, display_refresh
  );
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

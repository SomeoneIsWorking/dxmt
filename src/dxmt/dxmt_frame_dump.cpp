#include "dxmt_frame_dump.hpp"
#include "log/log.hpp"
#include "util_env.hpp"
#include "util_string.hpp"
#include "wsi_platform.hpp"
#include <algorithm>
#include <cmath>
#include <windows.h>

namespace dxmt {

namespace {

uint32_t
bytesPerPixel(WMTPixelFormat format) {
  switch (format) {
  case WMTPixelFormatRGBA16Float:
    return 8;
  case WMTPixelFormatBGRA8Unorm:
  case WMTPixelFormatBGRA8Unorm_sRGB:
  case WMTPixelFormatRGBA8Unorm:
  case WMTPixelFormatRGBA8Unorm_sRGB:
  case WMTPixelFormatRGB10A2Unorm:
    return 4;
  default:
    return 0;
  }
}

uint8_t
halfToByte(uint16_t h) {
  uint32_t exponent = (h >> 10) & 0x1f, mantissa = h & 0x3ff;
  float value = exponent ? std::ldexp(1.0f + mantissa / 1024.0f, int(exponent) - 15) : std::ldexp(mantissa / 1024.0f, -14);
  if (h & 0x8000)
    return 0;
  return value >= 1.0f ? 255 : uint8_t(value * 255.0f + 0.5f);
}

void
toRgb(WMTPixelFormat format, const uint8_t *p, uint8_t *rgb) {
  uint32_t v;
  switch (format) {
  case WMTPixelFormatBGRA8Unorm:
  case WMTPixelFormatBGRA8Unorm_sRGB:
    rgb[0] = p[2];
    rgb[1] = p[1];
    rgb[2] = p[0];
    break;
  case WMTPixelFormatRGB10A2Unorm:
    v = p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24);
    rgb[0] = uint8_t((v & 0x3ff) >> 2);
    rgb[1] = uint8_t(((v >> 10) & 0x3ff) >> 2);
    rgb[2] = uint8_t(((v >> 20) & 0x3ff) >> 2);
    break;
  case WMTPixelFormatRGBA16Float:
    rgb[0] = halfToByte(p[0] | (p[1] << 8));
    rgb[1] = halfToByte(p[2] | (p[3] << 8));
    rgb[2] = halfToByte(p[4] | (p[5] << 8));
    break;
  default:
    rgb[0] = p[0];
    rgb[1] = p[1];
    rgb[2] = p[2];
    break;
  }
}

// DXMT_FRAME_DUMP is a host path; Wine names it as a DOS path for CreateFileW.
std::wstring
dosPath(const std::string &unix_path) {
  using dos_name_fn = WCHAR *(CDECL *)(const char *);
  auto fn = reinterpret_cast<dos_name_fn>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "wine_get_dos_file_name"));
  if (!fn)
    return {};
  WCHAR *name = fn(unix_path.c_str());
  if (!name)
    return {};
  std::wstring result(name);
  HeapFree(GetProcessHeap(), 0, name);
  return result;
}

} // namespace

FrameDump::FrameDump() {
  folder_ = env::getEnvVar("DXMT_FRAME_DUMP");
  auto every = env::getEnvVar("DXMT_FRAME_DUMP_EVERY");
  if (!every.empty())
    every_ = std::strtoul(every.c_str(), nullptr, 10);
}

FrameDump::~FrameDump() {
  collect(true);
  for (auto &readback : spare_)
    wsi::aligned_free(readback.memory);
}

void
FrameDump::capture(WMT::Device device, WMT::CommandBuffer cmdbuf, WMT::Texture image) {
  if (folder_.empty())
    return;
  uint32_t n = ++frame_;
  if (n != 1 && (!every_ || n % every_))
    return;

  auto format = WMTPixelFormat(image.pixelFormat() & ~WMTPixelFormatAlphaIsOne);
  uint32_t bpp = bytesPerPixel(format);
  if (!bpp) {
    Logger::info(str::format("dxmt frame-dump: frame ", n, ", pixel format ", uint32_t(format), " not handled"));
    return;
  }
  Pending pending;
  pending.width = image.width();
  pending.height = image.height();
  pending.bytes_per_row = pending.width * bpp;
  pending.frame = n;
  pending.format = format;
  uint64_t length = uint64_t(pending.bytes_per_row) * pending.height;
  auto t0 = clock::now();
  auto spare = std::find_if(spare_.begin(), spare_.end(), [&](auto &readback) { return readback.length == length; });
  if (spare != spare_.end()) {
    pending.readback = std::move(*spare);
    spare_.erase(spare);
  } else {
    pending.readback.memory = wsi::aligned_malloc(length, DXMT_PAGE_SIZE);
    pending.readback.length = length;
    WMTBufferInfo info = {};
    info.length = length;
    info.options = WMTResourceStorageModeShared;
    info.memory.set(pending.readback.memory);
    pending.readback.buffer = device.newBuffer(info);
  }
  pending.allocate = clock::now() - t0;

  auto encoder = cmdbuf.blitCommandEncoder();
  wmtcmd_blit_copy_from_texture_to_buffer cmd = {};
  cmd.type = WMTBlitCommandCopyFromTextureToBuffer;
  cmd.next.set(nullptr);
  cmd.src = image.handle;
  cmd.size = {pending.width, pending.height, 1};
  cmd.dst = pending.readback.buffer.handle;
  cmd.bytes_per_row = pending.bytes_per_row;
  cmd.bytes_per_image = uint32_t(length);
  encoder.encodeCommands((const wmtcmd_blit_nop *)&cmd);
  encoder.endEncoding();

  pending.cmdbuf = cmdbuf;
  pending_.push_back(std::move(pending));
}

void
FrameDump::collect(bool wait) {
  for (auto it = pending_.begin(); it != pending_.end();) {
    if (wait)
      it->cmdbuf.waitUntilCompleted();
    auto status = it->cmdbuf.status();
    if (status != WMTCommandBufferStatusCompleted && status != WMTCommandBufferStatusError) {
      ++it;
      continue;
    }
    if (status == WMTCommandBufferStatusCompleted)
      write(*it);
    else
      Logger::info(str::format("dxmt frame-dump: frame ", it->frame, ", command buffer failed"));
    spare_.push_back(std::move(it->readback));
    it = pending_.erase(it);
  }
}

void
FrameDump::write(const Pending &pending) {
  auto t0 = clock::now();
  std::string path = str::format(folder_, "/frame-", GetCurrentProcessId(), "-", pending.frame, ".ppm");
  uint64_t pixels = uint64_t(pending.width) * pending.height, lit = 0, sum[3] = {};
  uint32_t bpp = pending.bytes_per_row / pending.width;
  std::vector<uint8_t> rgb(pixels * 3);
  auto src = static_cast<const uint8_t *>(pending.readback.memory);
  for (uint32_t y = 0; y < pending.height; y++) {
    for (uint32_t x = 0; x < pending.width; x++) {
      uint8_t *out = &rgb[(uint64_t(y) * pending.width + x) * 3];
      toRgb(pending.format, src + uint64_t(y) * pending.bytes_per_row + x * bpp, out);
      sum[0] += out[0];
      sum[1] += out[1];
      sum[2] += out[2];
      if (out[0] > 8 || out[1] > 8 || out[2] > 8)
        lit++;
    }
  }

  auto t1 = clock::now();
  HANDLE file = CreateFileW(dosPath(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    Logger::info(str::format("dxmt frame-dump: can't create ", path, ", error ", GetLastError()));
    return;
  }
  std::string header = str::format("P6\n", pending.width, " ", pending.height, "\n255\n");
  DWORD written;
  WriteFile(file, header.data(), header.size(), &written, nullptr);
  WriteFile(file, rgb.data(), rgb.size(), &written, nullptr);
  CloseHandle(file);
  auto t2 = clock::now();
  auto ms = [](clock::duration d) { return std::chrono::duration_cast<std::chrono::microseconds>(d).count() / 1000.0; };
  Logger::info(str::format(
      "dxmt frame-dump: ", path, " ", pending.width, "x", pending.height, ", ", (lit * 1000 / pixels) / 10.0,
      "% not black, mean ", sum[0] / pixels, ",", sum[1] / pixels, ",", sum[2] / pixels, "; ms allocating ",
      ms(pending.allocate), ", converting ", ms(t1 - t0), ", writing ", ms(t2 - t1)
  ));
}

} // namespace dxmt

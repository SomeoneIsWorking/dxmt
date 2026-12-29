#include "d3d9_format.hpp"
#include "dxgiformat.h"
#include "dxmt_format.hpp"
#include <cstring>

namespace dxmt {

namespace {

struct FormatMapping {
  D3DFORMAT format;
  DXGI_FORMAT dxgi; // the Metal texture's format, through DXMT's DXGI table
  uint32_t bytes_per_element;
  D3D9Upload upload;
  bool depth, stencil;
};

constexpr D3DFORMAT kINTZ = D3DFORMAT(MAKEFOURCC('I', 'N', 'T', 'Z'));

constexpr FormatMapping kFormats[] = {
    {D3DFMT_A8R8G8B8, DXGI_FORMAT_B8G8R8A8_UNORM, 4, D3D9Upload::Copy},
    {D3DFMT_X8R8G8B8, DXGI_FORMAT_B8G8R8A8_UNORM, 4, D3D9Upload::AlphaOne32},
    {D3DFMT_A8B8G8R8, DXGI_FORMAT_R8G8B8A8_UNORM, 4, D3D9Upload::Copy},
    {D3DFMT_X8B8G8R8, DXGI_FORMAT_R8G8B8A8_UNORM, 4, D3D9Upload::AlphaOne32},
    {D3DFMT_R5G6B5, DXGI_FORMAT_B5G6R5_UNORM, 2, D3D9Upload::Copy},
    {D3DFMT_A1R5G5B5, DXGI_FORMAT_B5G5R5A1_UNORM, 2, D3D9Upload::Copy},
    {D3DFMT_X1R5G5B5, DXGI_FORMAT_B5G5R5A1_UNORM, 2, D3D9Upload::AlphaOne1555},
    {D3DFMT_A4R4G4B4, DXGI_FORMAT_B4G4R4A4_UNORM, 2, D3D9Upload::Copy},
    {D3DFMT_X4R4G4B4, DXGI_FORMAT_B4G4R4A4_UNORM, 2, D3D9Upload::AlphaOne4444},
    {D3DFMT_A2B10G10R10, DXGI_FORMAT_R10G10B10A2_UNORM, 4, D3D9Upload::Copy},
    {D3DFMT_A8, DXGI_FORMAT_A8_UNORM, 1, D3D9Upload::Copy},
    {D3DFMT_L8, DXGI_FORMAT_B8G8R8A8_UNORM, 1, D3D9Upload::L8},
    {D3DFMT_A8L8, DXGI_FORMAT_B8G8R8A8_UNORM, 2, D3D9Upload::A8L8},
    {D3DFMT_A4L4, DXGI_FORMAT_B8G8R8A8_UNORM, 1, D3D9Upload::A4L4},
    {D3DFMT_P8, DXGI_FORMAT_B8G8R8A8_UNORM, 1, D3D9Upload::P8},
    {D3DFMT_V8U8, DXGI_FORMAT_R8G8_SNORM, 2, D3D9Upload::Copy},
    {D3DFMT_Q8W8V8U8, DXGI_FORMAT_R8G8B8A8_SNORM, 4, D3D9Upload::Copy},
    {D3DFMT_G16R16, DXGI_FORMAT_R16G16_UNORM, 4, D3D9Upload::Copy},
    {D3DFMT_A16B16G16R16, DXGI_FORMAT_R16G16B16A16_UNORM, 8, D3D9Upload::Copy},
    {D3DFMT_R16F, DXGI_FORMAT_R16_FLOAT, 2, D3D9Upload::Copy},
    {D3DFMT_G16R16F, DXGI_FORMAT_R16G16_FLOAT, 4, D3D9Upload::Copy},
    {D3DFMT_A16B16G16R16F, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, D3D9Upload::Copy},
    {D3DFMT_R32F, DXGI_FORMAT_R32_FLOAT, 4, D3D9Upload::Copy},
    {D3DFMT_G32R32F, DXGI_FORMAT_R32G32_FLOAT, 8, D3D9Upload::Copy},
    {D3DFMT_A32B32G32R32F, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, D3D9Upload::Copy},
    {D3DFMT_DXT1, DXGI_FORMAT_BC1_UNORM, 8, D3D9Upload::Copy},
    {D3DFMT_DXT2, DXGI_FORMAT_BC2_UNORM, 16, D3D9Upload::Copy},
    {D3DFMT_DXT3, DXGI_FORMAT_BC2_UNORM, 16, D3D9Upload::Copy},
    {D3DFMT_DXT4, DXGI_FORMAT_BC3_UNORM, 16, D3D9Upload::Copy},
    {D3DFMT_DXT5, DXGI_FORMAT_BC3_UNORM, 16, D3D9Upload::Copy},
    {D3DFMT_D16, DXGI_FORMAT_D16_UNORM, 2, D3D9Upload::Copy, true, false},
    {D3DFMT_D16_LOCKABLE, DXGI_FORMAT_D16_UNORM, 2, D3D9Upload::Copy, true, false},
    {D3DFMT_D24S8, DXGI_FORMAT_D24_UNORM_S8_UINT, 4, D3D9Upload::Copy, true, true},
    {D3DFMT_D24X8, DXGI_FORMAT_D24_UNORM_S8_UINT, 4, D3D9Upload::Copy, true, false},
    {D3DFMT_D24X4S4, DXGI_FORMAT_D24_UNORM_S8_UINT, 4, D3D9Upload::Copy, true, true},
    {D3DFMT_D32, DXGI_FORMAT_D32_FLOAT, 4, D3D9Upload::Copy, true, false},
    {D3DFMT_D32F_LOCKABLE, DXGI_FORMAT_D32_FLOAT, 4, D3D9Upload::Copy, true, false},
    {kINTZ, DXGI_FORMAT_D24_UNORM_S8_UINT, 4, D3D9Upload::Copy, true, true},
};

} // namespace

bool
D3D9QueryFormat(WMT::Device device, D3DFORMAT format, D3D9Format &out) {
  for (auto &mapping : kFormats) {
    if (mapping.format != format)
      continue;
    MTL_DXGI_FORMAT_DESC desc;
    if (MTLQueryDXGIFormat(device, mapping.dxgi, desc) < 0 || desc.PixelFormat == WMTPixelFormatInvalid)
      return false;
    out.format = format;
    out.pixel_format = desc.PixelFormat;
    out.bytes_per_element = mapping.bytes_per_element;
    out.metal_bytes_per_element = desc.BytesPerTexel;
    out.block = desc.Flag & MTL_DXGI_FORMAT_BC;
    out.depth = mapping.depth;
    out.stencil = mapping.stencil;
    out.upload = mapping.upload;
    return true;
  }
  return false;
}

uint32_t
D3D9RowBytes(const D3D9Format &format, uint32_t width) {
  return format.block ? ((width + 3) / 4) * format.bytes_per_element : width * format.bytes_per_element;
}

uint32_t
D3D9RowCount(const D3D9Format &format, uint32_t height) {
  return format.block ? (height + 3) / 4 : height;
}

uint32_t
D3D9MetalRowBytes(const D3D9Format &format, uint32_t width) {
  return format.block ? ((width + 3) / 4) * format.metal_bytes_per_element : width * format.metal_bytes_per_element;
}

void
D3D9ConvertRows(
    const D3D9Format &format, const uint8_t *src, uint32_t src_pitch, uint8_t *dst, uint32_t dst_pitch,
    uint32_t width, uint32_t rows, const PALETTEENTRY *palette
) {
  for (uint32_t y = 0; y < rows; y++, src += src_pitch, dst += dst_pitch) {
    switch (format.upload) {
    case D3D9Upload::Copy:
      std::memcpy(dst, src, D3D9MetalRowBytes(format, width));
      break;
    case D3D9Upload::AlphaOne32:
      for (uint32_t x = 0; x < width; x++) {
        std::memcpy(dst + x * 4, src + x * 4, 3);
        dst[x * 4 + 3] = 0xff;
      }
      break;
    case D3D9Upload::AlphaOne1555:
      for (uint32_t x = 0; x < width; x++) {
        uint16_t v;
        std::memcpy(&v, src + x * 2, 2);
        v |= 0x8000;
        std::memcpy(dst + x * 2, &v, 2);
      }
      break;
    case D3D9Upload::AlphaOne4444:
      for (uint32_t x = 0; x < width; x++) {
        uint16_t v;
        std::memcpy(&v, src + x * 2, 2);
        v |= 0xf000;
        std::memcpy(dst + x * 2, &v, 2);
      }
      break;
    case D3D9Upload::L8:
      for (uint32_t x = 0; x < width; x++) {
        uint8_t l = src[x];
        dst[x * 4 + 0] = dst[x * 4 + 1] = dst[x * 4 + 2] = l;
        dst[x * 4 + 3] = 0xff;
      }
      break;
    case D3D9Upload::A8L8:
      for (uint32_t x = 0; x < width; x++) {
        uint8_t l = src[x * 2], a = src[x * 2 + 1];
        dst[x * 4 + 0] = dst[x * 4 + 1] = dst[x * 4 + 2] = l;
        dst[x * 4 + 3] = a;
      }
      break;
    case D3D9Upload::A4L4:
      for (uint32_t x = 0; x < width; x++) {
        uint8_t l = (src[x] & 0xf) * 17, a = (src[x] >> 4) * 17;
        dst[x * 4 + 0] = dst[x * 4 + 1] = dst[x * 4 + 2] = l;
        dst[x * 4 + 3] = a;
      }
      break;
    case D3D9Upload::P8:
      for (uint32_t x = 0; x < width; x++) {
        const PALETTEENTRY &e = palette[src[x]];
        dst[x * 4 + 0] = e.peBlue;
        dst[x * 4 + 1] = e.peGreen;
        dst[x * 4 + 2] = e.peRed;
        dst[x * 4 + 3] = e.peFlags;
      }
      break;
    }
  }
}

bool
D3D9CanReadBack(const D3D9Format &format) {
  return !format.depth && format.upload != D3D9Upload::P8;
}

void
D3D9ConvertRowsBack(
    const D3D9Format &format, const uint8_t *src, uint32_t src_pitch, uint8_t *dst, uint32_t dst_pitch,
    uint32_t width, uint32_t rows
) {
  for (uint32_t y = 0; y < rows; y++, src += src_pitch, dst += dst_pitch) {
    switch (format.upload) {
    case D3D9Upload::Copy:
    case D3D9Upload::AlphaOne32:
    case D3D9Upload::AlphaOne1555:
    case D3D9Upload::AlphaOne4444:
      std::memcpy(dst, src, D3D9MetalRowBytes(format, width));
      break;
    case D3D9Upload::L8:
      for (uint32_t x = 0; x < width; x++)
        dst[x] = src[x * 4 + 2];
      break;
    case D3D9Upload::A8L8:
      for (uint32_t x = 0; x < width; x++) {
        dst[x * 2 + 0] = src[x * 4 + 2];
        dst[x * 2 + 1] = src[x * 4 + 3];
      }
      break;
    case D3D9Upload::A4L4:
      for (uint32_t x = 0; x < width; x++)
        dst[x] = uint8_t((src[x * 4 + 3] & 0xf0) | src[x * 4 + 2] >> 4);
      break;
    case D3D9Upload::P8:
      break;
    }
  }
}

WMTPixelFormat
D3D9SrgbPixelFormat(WMTPixelFormat format) {
  switch (format) {
  case WMTPixelFormatBGRA8Unorm:
    return WMTPixelFormatBGRA8Unorm_sRGB;
  case WMTPixelFormatRGBA8Unorm:
    return WMTPixelFormatRGBA8Unorm_sRGB;
  case WMTPixelFormatBC1_RGBA:
    return WMTPixelFormatBC1_RGBA_sRGB;
  case WMTPixelFormatBC2_RGBA:
    return WMTPixelFormatBC2_RGBA_sRGB;
  case WMTPixelFormatBC3_RGBA:
    return WMTPixelFormatBC3_RGBA_sRGB;
  default:
    return WMTPixelFormatInvalid;
  }
}

} // namespace dxmt

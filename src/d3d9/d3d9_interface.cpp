#include "d3d9_interface.hpp"
#include "d3d9_shader_msl.hpp"
#include "com/com_pointer.hpp"
#include "d3d9_device.hpp"
#include "d3d9_display.hpp"
#include "d3d9_format.hpp"
#include "log/log.hpp"
#include <cstring>

namespace dxmt {

HRESULT
CreateD3D9(bool extended, IDirect3D9Ex **ppDirect3D9Ex) {
  if (!ppDirect3D9Ex)
    return D3DERR_INVALIDCALL;
  *ppDirect3D9Ex = nullptr;

  auto devices = WMT::CopyAllDevices();
  if (!devices || devices.count() == 0) {
    ERR("d3d9: no Metal device");
    return D3DERR_NOTAVAILABLE;
  }
  *ppDirect3D9Ex = new MTLD3D9Interface(extended, devices.object(0));
  return D3D_OK;
}

// Windows' display formats. The 16-bit ones are emulated: the display stays 32-bit and the presenter
// converts the 16-bit back buffer when it draws it.
static bool
IsSupportedDisplayFormat(D3DFORMAT format) {
  return format == D3DFMT_X8R8G8B8 || format == D3DFMT_R5G6B5 || format == D3DFMT_X1R5G5B5;
}

static bool
IsSupportedBackBufferFormat(D3DFORMAT format, bool windowed) {
  switch (format) {
  case D3DFMT_X8R8G8B8:
  case D3DFMT_A8R8G8B8:
  case D3DFMT_R5G6B5:
  case D3DFMT_X1R5G5B5:
  case D3DFMT_A1R5G5B5:
    return true;
  default:
    return windowed && format == D3DFMT_UNKNOWN;
  }
}

// A full-screen back buffer has the display format's layout, with or without alpha.
static bool
BackBufferMatchesDisplay(D3DFORMAT display, D3DFORMAT back_buffer) {
  switch (display) {
  case D3DFMT_X8R8G8B8:
    return back_buffer == D3DFMT_X8R8G8B8 || back_buffer == D3DFMT_A8R8G8B8;
  case D3DFMT_X1R5G5B5:
    return back_buffer == D3DFMT_X1R5G5B5 || back_buffer == D3DFMT_A1R5G5B5;
  default:
    return back_buffer == display;
  }
}

MTLD3D9Interface::MTLD3D9Interface(bool extended, WMT::Device device) : extended_(extended), device_(device) {}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::QueryInterface(REFIID riid, void **ppvObject) {
  return D3D9Logged(nullptr, "IDirect3D9", "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3D9) || (extended_ && riid == __uuidof(IDirect3D9Ex))) {
      *ppvObject = ref(this);
      return S_OK;
    }
    if (riid == __uuidof(IDxmtLegacyD3DInterfaceBridge)) {
      *ppvObject = ref(&bridge_);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::RegisterSoftwareDevice(void *pInitializeFunction) {
  return D3D9Logged(nullptr, "IDirect3D9", "RegisterSoftwareDevice", 0, this, [&]() -> HRESULT {
    return D3DERR_INVALIDCALL;
  });
}

UINT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterCount() {
  return D3D9Logged(nullptr, "IDirect3D9", "GetAdapterCount", 0, this, [&]() -> UINT {
    return 1;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterIdentifier(UINT Adapter, DWORD Flags, D3DADAPTER_IDENTIFIER9 *pIdentifier) {
  return D3D9Logged(nullptr, "IDirect3D9", "GetAdapterIdentifier", 0, this, [&]() -> HRESULT {
    if (Adapter != 0 || !pIdentifier)
      return D3DERR_INVALIDCALL;
    std::memset(pIdentifier, 0, sizeof(*pIdentifier));
    // games open System32\<Driver> to date the driver; winemetal.dll is the module that drives Metal
    std::strncpy(pIdentifier->Driver, "winemetal.dll", sizeof(pIdentifier->Driver) - 1);
    auto name = device_.name().getUTF8String();
    std::strncpy(pIdentifier->Description, name.c_str(), sizeof(pIdentifier->Description) - 1);
    std::strncpy(pIdentifier->DeviceName, "\\\\.\\DISPLAY1", sizeof(pIdentifier->DeviceName) - 1);
    pIdentifier->DriverVersion.QuadPart = 0x0000000A00000000ull;
    pIdentifier->VendorId = 0x106B; // Apple
    uint64_t registry_id = device_.registryID();
    std::memcpy(&pIdentifier->DeviceIdentifier, &registry_id, sizeof(registry_id));
    pIdentifier->WHQLLevel = 1;
    return D3D_OK;
  });
}

UINT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterModeCount(UINT Adapter, D3DFORMAT Format) {
  return D3D9Logged(nullptr, "IDirect3D9", "GetAdapterModeCount", 0, this, [&]() -> UINT {
    if (Adapter != 0)
      return 0;
    return UINT(D3D9DisplayModes(Format).size());
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::EnumAdapterModes(UINT Adapter, D3DFORMAT Format, UINT Mode, D3DDISPLAYMODE *pMode) {
  return D3D9Logged(nullptr, "IDirect3D9", "EnumAdapterModes", 0, this, [&]() -> HRESULT {
    if (Adapter != 0 || !pMode)
      return D3DERR_INVALIDCALL;
    auto modes = D3D9DisplayModes(Format);
    if (Mode >= modes.size())
      return D3DERR_INVALIDCALL;
    pMode->Width = modes[Mode].Width;
    pMode->Height = modes[Mode].Height;
    pMode->RefreshRate = modes[Mode].RefreshRate;
    pMode->Format = modes[Mode].Format;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterDisplayMode(UINT Adapter, D3DDISPLAYMODE *pMode) {
  return D3D9Logged(nullptr, "IDirect3D9", "GetAdapterDisplayMode", 0, this, [&]() -> HRESULT {
    if (Adapter != 0 || !pMode)
      return D3DERR_INVALIDCALL;
    D3DDISPLAYMODEEX mode;
    if (!D3D9CurrentDisplayMode(mode))
      return D3DERR_NOTAVAILABLE;
    pMode->Width = mode.Width;
    pMode->Height = mode.Height;
    pMode->RefreshRate = mode.RefreshRate;
    pMode->Format = mode.Format;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDeviceType(
    UINT Adapter, D3DDEVTYPE DevType, D3DFORMAT AdapterFormat, D3DFORMAT BackBufferFormat, BOOL bWindowed
) {
  return D3D9Logged(nullptr, "IDirect3D9", "CheckDeviceType", 0, this, [&]() -> HRESULT {
    if (Adapter != 0)
      return D3DERR_INVALIDCALL;
    if (!IsSupportedDisplayFormat(AdapterFormat) || !IsSupportedBackBufferFormat(BackBufferFormat, bWindowed) ||
        (!bWindowed && !BackBufferMatchesDisplay(AdapterFormat, BackBufferFormat))) {
      WARN("d3d9: CheckDeviceType: no display ", AdapterFormat, " with back buffer ", BackBufferFormat,
           bWindowed ? " windowed" : " full screen");
      return D3DERR_NOTAVAILABLE;
    }
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDeviceFormat(
    UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, DWORD Usage, D3DRESOURCETYPE RType,
    D3DFORMAT CheckFormat
) {
  return D3D9Logged(nullptr, "IDirect3D9", "CheckDeviceFormat", 0, this, [&]() -> HRESULT {
    if (Adapter != 0)
      return D3DERR_INVALIDCALL;
    D3D9Format format;
    if (!D3D9QueryFormat(device(), CheckFormat, format))
      return D3DERR_NOTAVAILABLE;
    bool volume = RType == D3DRTYPE_VOLUME || RType == D3DRTYPE_VOLUMETEXTURE;
    if (RType != D3DRTYPE_SURFACE && RType != D3DRTYPE_TEXTURE && RType != D3DRTYPE_CUBETEXTURE && !volume)
      return D3DERR_NOTAVAILABLE;
    // Volumes are sampled only: no render targets, depth or generated mips.
    if (volume && (format.depth || (Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL | D3DUSAGE_AUTOGENMIPMAP))))
      return D3DERR_NOTAVAILABLE;
    constexpr DWORD kUnsupported = D3DUSAGE_QUERY_LEGACYBUMPMAP | D3DUSAGE_DMAP;
    if (Usage & kUnsupported)
      return D3DERR_NOTAVAILABLE;
    // sRGB reads and writes go through the format's sRGB view.
    if ((Usage & (D3DUSAGE_QUERY_SRGBREAD | D3DUSAGE_QUERY_SRGBWRITE)) &&
        D3D9SrgbPixelFormat(format.pixel_format) == WMTPixelFormatInvalid)
      return D3DERR_NOTAVAILABLE;
    if (format.depth) {
      // Depth formats are depth-stencil surfaces only: the fixed function doesn't sample them.
      return RType == D3DRTYPE_SURFACE && !(Usage & ~DWORD(D3DUSAGE_DEPTHSTENCIL)) ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    if (Usage & D3DUSAGE_DEPTHSTENCIL)
      return D3DERR_NOTAVAILABLE;
    // Converted formats upload through a wider Metal format, so rendering to them can't be read back.
    bool same_layout = format.upload == D3D9Upload::Copy || format.upload == D3D9Upload::AlphaOne32 ||
                       format.upload == D3D9Upload::AlphaOne1555 || format.upload == D3D9Upload::AlphaOne4444;
    if ((Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_QUERY_POSTPIXELSHADER_BLENDING)) && (format.block || !same_layout))
      return D3DERR_NOTAVAILABLE;
    if ((Usage & D3DUSAGE_AUTOGENMIPMAP) && format.block)
      return D3DOK_NOAUTOGEN;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDeviceMultiSampleType(
    UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SurfaceFormat, BOOL Windowed, D3DMULTISAMPLE_TYPE MultiSampleType,
    DWORD *pQualityLevels
) {
  return D3D9Logged(nullptr, "IDirect3D9", "CheckDeviceMultiSampleType", 0, this, [&]() -> HRESULT {
    if (Adapter != 0)
      return D3DERR_INVALIDCALL;
    if (pQualityLevels)
      *pQualityLevels = MultiSampleType == D3DMULTISAMPLE_NONE ? 1 : 0;
    return MultiSampleType == D3DMULTISAMPLE_NONE ? D3D_OK : D3DERR_NOTAVAILABLE;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDepthStencilMatch(
    UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, D3DFORMAT RenderTargetFormat,
    D3DFORMAT DepthStencilFormat
) {
  return D3D9Logged(nullptr, "IDirect3D9", "CheckDepthStencilMatch", 0, this, [&]() -> HRESULT {
    if (Adapter != 0)
      return D3DERR_INVALIDCALL;
    D3D9Format color, depth;
    if (!D3D9QueryFormat(device(), RenderTargetFormat, color) || color.depth ||
        !D3D9QueryFormat(device(), DepthStencilFormat, depth) || !depth.depth)
      return D3DERR_NOTAVAILABLE;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CheckDeviceFormatConversion(
    UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SourceFormat, D3DFORMAT TargetFormat
) {
  return D3D9Logged(nullptr, "IDirect3D9", "CheckDeviceFormatConversion", 0, this, [&]() -> HRESULT {
    if (Adapter != 0)
      return D3DERR_INVALIDCALL;
    // StretchRect converts between color formats by drawing.
    D3D9Format source, target;
    if (!D3D9QueryFormat(device(), SourceFormat, source) || source.depth || source.block ||
        !D3D9QueryFormat(device(), TargetFormat, target) || target.depth || target.block)
      return D3DERR_NOTAVAILABLE;
    return D3D_OK;
  });
}

void
MTLD3D9Interface::fillCaps(D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps) {
  std::memset(pCaps, 0, sizeof(*pCaps));
  pCaps->DeviceType = DeviceType;
  pCaps->AdapterOrdinal = 0;
  pCaps->Caps2 = D3DCAPS2_CANAUTOGENMIPMAP | D3DCAPS2_DYNAMICTEXTURES | D3DCAPS2_FULLSCREENGAMMA;
  pCaps->Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD | D3DCAPS3_COPY_TO_VIDMEM | D3DCAPS3_COPY_TO_SYSTEMMEM;
  pCaps->PresentationIntervals = D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_ONE;
  pCaps->DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
                   D3DDEVCAPS_TLVERTEXVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_HWRASTERIZATION |
                   D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_DRAWPRIMITIVES2 | D3DDEVCAPS_DRAWPRIMITIVES2EX |
                   D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_PUREDEVICE;
  pCaps->PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW |
                             D3DPMISCCAPS_CULLCCW | D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_CLIPPLANESCALEDPOINTS |
                             D3DPMISCCAPS_TSSARGTEMP | D3DPMISCCAPS_BLENDOP | D3DPMISCCAPS_FOGANDSPECULARALPHA |
                             D3DPMISCCAPS_SEPARATEALPHABLEND | D3DPMISCCAPS_PERSTAGECONSTANT |
                             D3DPMISCCAPS_FOGVERTEXCLAMPED;
  pCaps->RasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX |
                      D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_MIPMAPLODBIAS | D3DPRASTERCAPS_FOGRANGE |
                      D3DPRASTERCAPS_ANISOTROPY | D3DPRASTERCAPS_WFOG | D3DPRASTERCAPS_ZFOG |
                      D3DPRASTERCAPS_SCISSORTEST | D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS | D3DPRASTERCAPS_DEPTHBIAS;
  constexpr DWORD kCompareCaps = D3DPCMPCAPS_NEVER | D3DPCMPCAPS_LESS | D3DPCMPCAPS_EQUAL | D3DPCMPCAPS_LESSEQUAL |
                                 D3DPCMPCAPS_GREATER | D3DPCMPCAPS_NOTEQUAL | D3DPCMPCAPS_GREATEREQUAL |
                                 D3DPCMPCAPS_ALWAYS;
  pCaps->ZCmpCaps = kCompareCaps;
  pCaps->AlphaCmpCaps = kCompareCaps;
  constexpr DWORD kBlendCaps = D3DPBLENDCAPS_ZERO | D3DPBLENDCAPS_ONE | D3DPBLENDCAPS_SRCCOLOR |
                               D3DPBLENDCAPS_INVSRCCOLOR | D3DPBLENDCAPS_SRCALPHA | D3DPBLENDCAPS_INVSRCALPHA |
                               D3DPBLENDCAPS_DESTALPHA | D3DPBLENDCAPS_INVDESTALPHA | D3DPBLENDCAPS_DESTCOLOR |
                               D3DPBLENDCAPS_INVDESTCOLOR | D3DPBLENDCAPS_SRCALPHASAT | D3DPBLENDCAPS_BOTHSRCALPHA |
                               D3DPBLENDCAPS_BOTHINVSRCALPHA | D3DPBLENDCAPS_BLENDFACTOR;
  pCaps->SrcBlendCaps = kBlendCaps;
  pCaps->DestBlendCaps = kBlendCaps;
  pCaps->ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB |
                     D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGGOURAUD;
  pCaps->TextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_PROJECTED |
                       D3DPTEXTURECAPS_CUBEMAP | D3DPTEXTURECAPS_MIPMAP | D3DPTEXTURECAPS_MIPCUBEMAP |
                       D3DPTEXTURECAPS_VOLUMEMAP | D3DPTEXTURECAPS_MIPVOLUMEMAP;
  constexpr DWORD kFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                                D3DPTFILTERCAPS_MINFANISOTROPIC | D3DPTFILTERCAPS_MIPFPOINT |
                                D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR |
                                D3DPTFILTERCAPS_MAGFANISOTROPIC;
  pCaps->TextureFilterCaps = kFilterCaps;
  pCaps->CubeTextureFilterCaps = kFilterCaps;
  pCaps->VolumeTextureFilterCaps = kFilterCaps;
  pCaps->VertexTextureFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                                   D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
  pCaps->StretchRectFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                                 D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
  pCaps->TextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP |
                              D3DPTADDRESSCAPS_BORDER | D3DPTADDRESSCAPS_INDEPENDENTUV |
                              D3DPTADDRESSCAPS_MIRRORONCE;
  pCaps->VolumeTextureAddressCaps = pCaps->TextureAddressCaps;
  pCaps->LineCaps = D3DLINECAPS_TEXTURE | D3DLINECAPS_ZTEST | D3DLINECAPS_BLEND | D3DLINECAPS_ALPHACMP |
                    D3DLINECAPS_FOG;
  pCaps->StencilCaps = D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_ZERO | D3DSTENCILCAPS_REPLACE |
                       D3DSTENCILCAPS_INCRSAT | D3DSTENCILCAPS_DECRSAT | D3DSTENCILCAPS_INVERT |
                       D3DSTENCILCAPS_INCR | D3DSTENCILCAPS_DECR | D3DSTENCILCAPS_TWOSIDED;
  pCaps->TextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 | D3DTEXOPCAPS_SELECTARG2 |
                         D3DTEXOPCAPS_MODULATE | D3DTEXOPCAPS_MODULATE2X | D3DTEXOPCAPS_MODULATE4X |
                         D3DTEXOPCAPS_ADD | D3DTEXOPCAPS_ADDSIGNED | D3DTEXOPCAPS_ADDSIGNED2X |
                         D3DTEXOPCAPS_SUBTRACT | D3DTEXOPCAPS_ADDSMOOTH | D3DTEXOPCAPS_BLENDDIFFUSEALPHA |
                         D3DTEXOPCAPS_BLENDTEXTUREALPHA | D3DTEXOPCAPS_BLENDFACTORALPHA |
                         D3DTEXOPCAPS_BLENDTEXTUREALPHAPM | D3DTEXOPCAPS_BLENDCURRENTALPHA |
                         D3DTEXOPCAPS_MODULATEALPHA_ADDCOLOR | D3DTEXOPCAPS_MODULATECOLOR_ADDALPHA |
                         D3DTEXOPCAPS_MODULATEINVALPHA_ADDCOLOR | D3DTEXOPCAPS_MODULATEINVCOLOR_ADDALPHA |
                         D3DTEXOPCAPS_DOTPRODUCT3 | D3DTEXOPCAPS_MULTIPLYADD | D3DTEXOPCAPS_LERP;
  pCaps->VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 | D3DVTXPCAPS_DIRECTIONALLIGHTS |
                                D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER |
                                D3DVTXPCAPS_TEXGEN_SPHEREMAP;
  pCaps->DevCaps2 = D3DDEVCAPS2_STREAMOFFSET | D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES;
  pCaps->MaxTextureWidth = 8192;
  pCaps->MaxTextureHeight = 8192;
  pCaps->MaxVolumeExtent = 2048;
  pCaps->MaxTextureRepeat = 8192;
  pCaps->MaxTextureAspectRatio = 8192;
  pCaps->MaxAnisotropy = 16;
  pCaps->MaxVertexW = 1e10f;
  pCaps->GuardBandLeft = -32768.0f;
  pCaps->GuardBandTop = -32768.0f;
  pCaps->GuardBandRight = 32768.0f;
  pCaps->GuardBandBottom = 32768.0f;
  pCaps->FVFCaps = 8; // texture coordinate sets
  pCaps->MaxTextureBlendStages = 8;
  pCaps->MaxSimultaneousTextures = 8;
  pCaps->MaxActiveLights = 8;
  pCaps->MaxUserClipPlanes = 6;
  pCaps->MaxPointSize = 256.0f;
  pCaps->MaxPrimitiveCount = 0x00FFFFFF;
  pCaps->MaxVertexIndex = 0x00FFFFFF;
  pCaps->MaxStreams = 16;
  pCaps->MaxStreamStride = 508;
  pCaps->VertexShaderVersion = D3DVS_VERSION(3, 0);
  pCaps->PixelShaderVersion = D3DPS_VERSION(3, 0);
  pCaps->MaxVertexShaderConst = kD3D9VSFloatConstants;
  pCaps->PixelShader1xMaxValue = 8.0f;
  pCaps->VS20Caps.Caps = D3DVS20CAPS_PREDICATION;
  pCaps->VS20Caps.DynamicFlowControlDepth = D3DVS20_MAX_DYNAMICFLOWCONTROLDEPTH;
  pCaps->VS20Caps.NumTemps = D3DVS20_MAX_NUMTEMPS;
  pCaps->VS20Caps.StaticFlowControlDepth = D3DVS20_MAX_STATICFLOWCONTROLDEPTH;
  pCaps->PS20Caps.Caps = D3DPS20CAPS_ARBITRARYSWIZZLE | D3DPS20CAPS_GRADIENTINSTRUCTIONS |
                         D3DPS20CAPS_PREDICATION | D3DPS20CAPS_NODEPENDENTREADLIMIT |
                         D3DPS20CAPS_NOTEXINSTRUCTIONLIMIT;
  pCaps->PS20Caps.DynamicFlowControlDepth = D3DPS20_MAX_DYNAMICFLOWCONTROLDEPTH;
  pCaps->PS20Caps.NumTemps = D3DPS20_MAX_NUMTEMPS;
  pCaps->PS20Caps.StaticFlowControlDepth = D3DPS20_MAX_STATICFLOWCONTROLDEPTH;
  pCaps->PS20Caps.NumInstructionSlots = D3DPS20_MAX_NUMINSTRUCTIONSLOTS;
  pCaps->MaxVShaderInstructionsExecuted = 0xffffffff;
  pCaps->MaxPShaderInstructionsExecuted = 0xffffffff;
  pCaps->MaxVertexShader30InstructionSlots = 32768;
  pCaps->MaxPixelShader30InstructionSlots = 32768;
  pCaps->NumSimultaneousRTs = 1;
  pCaps->MasterAdapterOrdinal = 0;
  pCaps->AdapterOrdinalInGroup = 0;
  pCaps->NumberOfAdaptersInGroup = 1;
  pCaps->DeclTypes = D3DDTCAPS_UBYTE4 | D3DDTCAPS_UBYTE4N | D3DDTCAPS_SHORT2N | D3DDTCAPS_SHORT4N |
                     D3DDTCAPS_USHORT2N | D3DDTCAPS_USHORT4N | D3DDTCAPS_UDEC3 | D3DDTCAPS_DEC3N |
                     D3DDTCAPS_FLOAT16_2 | D3DDTCAPS_FLOAT16_4;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetDeviceCaps(UINT Adapter, D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps) {
  return D3D9Logged(nullptr, "IDirect3D9", "GetDeviceCaps", 0, this, [&]() -> HRESULT {
    if (Adapter != 0 || !pCaps)
      return D3DERR_INVALIDCALL;
    fillCaps(DeviceType, pCaps);
    return D3D_OK;
  });
}

HMONITOR STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterMonitor(UINT Adapter) {
  return D3D9Logged(nullptr, "IDirect3D9", "GetAdapterMonitor", 0, this, [&]() -> HMONITOR {
    if (Adapter != 0)
      return nullptr;
    POINT origin = {0, 0};
    return MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CreateDevice(
    UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow, DWORD BehaviorFlags,
    D3DPRESENT_PARAMETERS *pPresentationParameters, IDirect3DDevice9 **ppReturnedDeviceInterface
) {
  return D3D9Logged(nullptr, "IDirect3D9", "CreateDevice", 0, this, [&]() -> HRESULT {
    IDirect3DDevice9Ex *device = nullptr;
    if (!ppReturnedDeviceInterface)
      return D3DERR_INVALIDCALL;
    *ppReturnedDeviceInterface = nullptr;
    HRESULT hr = CreateDeviceEx(Adapter, DeviceType, hFocusWindow, BehaviorFlags, pPresentationParameters, nullptr, &device);
    *ppReturnedDeviceInterface = device;
    return hr;
  });
}

UINT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterModeCountEx(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter) {
  return D3D9Logged(nullptr, "IDirect3D9", "GetAdapterModeCountEx", 0, this, [&]() -> UINT {
    if (Adapter != 0 || !pFilter)
      return 0;
    return UINT(D3D9DisplayModes(pFilter->Format).size());
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::EnumAdapterModesEx(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter, UINT Mode, D3DDISPLAYMODEEX *pMode) {
  return D3D9Logged(nullptr, "IDirect3D9", "EnumAdapterModesEx", 0, this, [&]() -> HRESULT {
    if (Adapter != 0 || !pFilter || !pMode)
      return D3DERR_INVALIDCALL;
    auto modes = D3D9DisplayModes(pFilter->Format);
    if (Mode >= modes.size())
      return D3DERR_INVALIDCALL;
    *pMode = modes[Mode];
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterDisplayModeEx(UINT Adapter, D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) {
  return D3D9Logged(nullptr, "IDirect3D9", "GetAdapterDisplayModeEx", 0, this, [&]() -> HRESULT {
    if (Adapter != 0 || !pMode)
      return D3DERR_INVALIDCALL;
    if (!D3D9CurrentDisplayMode(*pMode))
      return D3DERR_NOTAVAILABLE;
    if (pRotation)
      *pRotation = D3DDISPLAYROTATION_IDENTITY;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::CreateDeviceEx(
    UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow, DWORD BehaviorFlags,
    D3DPRESENT_PARAMETERS *pPresentationParameters, D3DDISPLAYMODEEX *pFullscreenDisplayMode,
    IDirect3DDevice9Ex **ppReturnedDeviceInterface
) {
  return D3D9Logged(nullptr, "IDirect3D9", "CreateDeviceEx", 0, this, [&]() -> HRESULT {
    if (!ppReturnedDeviceInterface || !pPresentationParameters || Adapter != 0)
      return D3DERR_INVALIDCALL;
    *ppReturnedDeviceInterface = nullptr;

    if (!IsSupportedBackBufferFormat(pPresentationParameters->BackBufferFormat, pPresentationParameters->Windowed)) {
      ERR("d3d9: unsupported back buffer format ", pPresentationParameters->BackBufferFormat);
      return D3DERR_NOTAVAILABLE;
    }

    auto device = new MTLD3D9Device(this, DeviceType, hFocusWindow, BehaviorFlags, extended_);
    HRESULT hr = device->initialize(*pPresentationParameters);
    if (FAILED(hr)) {
      device->Release();
      return hr;
    }
    // the device fills in defaulted parameters (zero size, unknown format)
    D3DPRESENT_PARAMETERS actual;
    IDirect3DSwapChain9 *swapchain = nullptr;
    if (SUCCEEDED(device->GetSwapChain(0, &swapchain))) {
      if (SUCCEEDED(swapchain->GetPresentParameters(&actual)))
        *pPresentationParameters = actual;
      swapchain->Release();
    }
    *ppReturnedDeviceInterface = device;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Interface::GetAdapterLUID(UINT Adapter, LUID *pLUID) {
  return D3D9Logged(nullptr, "IDirect3D9", "GetAdapterLUID", 0, this, [&]() -> HRESULT {
    if (Adapter != 0 || !pLUID)
      return D3DERR_INVALIDCALL;
    uint64_t registry_id = device_.registryID();
    pLUID->LowPart = DWORD(registry_id);
    pLUID->HighPart = LONG(registry_id >> 32);
    return D3D_OK;
  });
}

} // namespace dxmt

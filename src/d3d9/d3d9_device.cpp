#include "d3d9_device.hpp"
#include "dxmt_context.hpp"
#include <algorithm>
#include <cstring>

namespace dxmt {

IDirect3DDevice9Ex *
D3D9DeviceAsInterface(MTLD3D9Device *device) {
  return device;
}

static D3DMATRIX
IdentityMatrix() {
  D3DMATRIX m = {};
  m._11 = m._22 = m._33 = m._44 = 1.0f;
  return m;
}

MTLD3D9Device::MTLD3D9Device(
    MTLD3D9Interface *parent, D3DDEVTYPE device_type, HWND focus_window, DWORD behavior_flags, bool extended
) :
    parent_(parent),
    device_type_(device_type),
    focus_window_(focus_window),
    behavior_flags_(behavior_flags),
    extended_(extended) {
  dxmt_device_ = CreateDXMTDevice({.device = parent->device()});
  fixed_function_ = std::make_unique<D3D9FixedFunction>(dxmt_device_->device());
  for (auto &m : transforms_)
    m = IdentityMatrix();
}

MTLD3D9Device::~MTLD3D9Device() {
  waitIdle();
  stream0_ = nullptr;
  render_target_ = nullptr;
  swapchain_ = nullptr;
}

HRESULT
MTLD3D9Device::initialize(const D3DPRESENT_PARAMETERS &params) {
  HWND window = params.hDeviceWindow ? params.hDeviceWindow : focus_window_;
  if (!window) {
    ERR("d3d9: no device window");
    return D3DERR_INVALIDCALL;
  }

  auto swapchain = new MTLD3D9SwapChain(this, window, params);
  swapchain_ = swapchain;
  if (!swapchain->initialize()) {
    swapchain_ = nullptr;
    return D3DERR_NOTAVAILABLE;
  }
  render_target_ = swapchain->backBuffer();

  D3D9InitDefaultState({render_states_, texture_stage_states_, sampler_states_}, params.EnableAutoDepthStencil);

  auto &pp = swapchain->presentParameters();
  viewport_ = {0, 0, pp.BackBufferWidth, pp.BackBufferHeight, 0.0f, 1.0f};
  scissor_ = {0, 0, LONG(pp.BackBufferWidth), LONG(pp.BackBufferHeight)};
  return D3D_OK;
}

void
MTLD3D9Device::waitIdle() {
  auto &q = queue();
  uint64_t seq = q.CurrentSeqId();
  q.CommitCurrentChunk();
  q.WaitCPUFence(seq);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::QueryInterface(REFIID riid, void **ppvObject) {
  if (!ppvObject)
    return E_POINTER;
  *ppvObject = nullptr;
  if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DDevice9) ||
      (extended_ && riid == __uuidof(IDirect3DDevice9Ex))) {
    *ppvObject = ref(this);
    return S_OK;
  }
  return E_NOINTERFACE;
}

/* ---- device-level queries ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::TestCooperativeLevel() {
  return D3D_OK;
}

UINT STDMETHODCALLTYPE
MTLD3D9Device::GetAvailableTextureMem() {
  uint64_t size = mtlDevice().recommendedMaxWorkingSetSize();
  uint64_t limit = 0xFFE00000ull; // stay below 4 GiB, MB aligned
  return UINT(std::min(size, limit) & ~0xFFFFFull);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::EvictManagedResources() {
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDirect3D(IDirect3D9 **ppD3D9) {
  if (!ppD3D9)
    return D3DERR_INVALIDCALL;
  *ppD3D9 = ref(parent_.ptr());
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDeviceCaps(D3DCAPS9 *pCaps) {
  if (!pCaps)
    return D3DERR_INVALIDCALL;
  parent_->fillCaps(device_type_, pCaps);
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDisplayMode(UINT iSwapChain, D3DDISPLAYMODE *pMode) {
  if (iSwapChain != 0)
    return D3DERR_INVALIDCALL;
  return parent_->GetAdapterDisplayMode(0, pMode);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *pParameters) {
  if (!pParameters)
    return D3DERR_INVALIDCALL;
  pParameters->AdapterOrdinal = 0;
  pParameters->DeviceType = device_type_;
  pParameters->hFocusWindow = focus_window_;
  pParameters->BehaviorFlags = behavior_flags_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetCursorProperties(UINT XHotSpot, UINT YHotSpot, IDirect3DSurface9 *pCursorBitmap) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

void STDMETHODCALLTYPE
MTLD3D9Device::SetCursorPosition(int X, int Y, DWORD Flags) {
  D3D9_STUB_LOG();
}

BOOL STDMETHODCALLTYPE
MTLD3D9Device::ShowCursor(BOOL bShow) {
  D3D9_STUB_LOG();
  return FALSE;
}

/* ---- swap chain ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *pPresentationParameters, IDirect3DSwapChain9 **pSwapChain) {
  D3D9_STUB_LOG();
  if (pSwapChain)
    *pSwapChain = nullptr;
  return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetSwapChain(UINT iSwapChain, IDirect3DSwapChain9 **pSwapChain) {
  if (!pSwapChain)
    return D3DERR_INVALIDCALL;
  *pSwapChain = nullptr;
  if (iSwapChain != 0)
    return D3DERR_INVALIDCALL;
  *pSwapChain = ref(swapchain_.ptr());
  return D3D_OK;
}

UINT STDMETHODCALLTYPE
MTLD3D9Device::GetNumberOfSwapChains() {
  return 1;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::Reset(D3DPRESENT_PARAMETERS *pPresentationParameters) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::Present(const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion) {
  return swapchain_->Present(pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion, 0);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::PresentEx(
    const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion,
    DWORD dwFlags
) {
  return swapchain_->Present(pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion, dwFlags);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetBackBuffer(UINT iSwapChain, UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9 **ppBackBuffer) {
  if (iSwapChain != 0) {
    if (ppBackBuffer)
      *ppBackBuffer = nullptr;
    return D3DERR_INVALIDCALL;
  }
  return swapchain_->GetBackBuffer(iBackBuffer, Type, ppBackBuffer);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetRasterStatus(UINT iSwapChain, D3DRASTER_STATUS *pRasterStatus) {
  if (iSwapChain != 0)
    return D3DERR_INVALIDCALL;
  return swapchain_->GetRasterStatus(pRasterStatus);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetDialogBoxMode(BOOL bEnableDialogs) {
  return D3D_OK;
}

void STDMETHODCALLTYPE
MTLD3D9Device::SetGammaRamp(UINT iSwapChain, DWORD Flags, const D3DGAMMARAMP *pRamp) {
  D3D9_STUB_LOG();
}

void STDMETHODCALLTYPE
MTLD3D9Device::GetGammaRamp(UINT iSwapChain, D3DGAMMARAMP *pRamp) {
  if (!pRamp)
    return;
  for (unsigned i = 0; i < 256; i++) {
    WORD v = WORD(i * 257);
    pRamp->red[i] = pRamp->green[i] = pRamp->blue[i] = v;
  }
}

/* ---- resources ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateTexture(
    UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DTexture9 **ppTexture,
    HANDLE *pSharedHandle
) {
  D3D9_STUB_LOG();
  if (ppTexture)
    *ppTexture = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateVolumeTexture(
    UINT Width, UINT Height, UINT Depth, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool,
    IDirect3DVolumeTexture9 **ppVolumeTexture, HANDLE *pSharedHandle
) {
  D3D9_STUB_LOG();
  if (ppVolumeTexture)
    *ppVolumeTexture = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateCubeTexture(
    UINT EdgeLength, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DCubeTexture9 **ppCubeTexture,
    HANDLE *pSharedHandle
) {
  D3D9_STUB_LOG();
  if (ppCubeTexture)
    *ppCubeTexture = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateVertexBuffer(
    UINT Length, DWORD Usage, DWORD FVF, D3DPOOL Pool, IDirect3DVertexBuffer9 **ppVertexBuffer, HANDLE *pSharedHandle
) {
  if (!ppVertexBuffer)
    return D3DERR_INVALIDCALL;
  *ppVertexBuffer = nullptr;
  if (!Length || pSharedHandle)
    return D3DERR_INVALIDCALL;
  D3DVERTEXBUFFER_DESC desc = {};
  desc.Format = D3DFMT_VERTEXDATA;
  desc.Type = D3DRTYPE_VERTEXBUFFER;
  desc.Usage = Usage;
  desc.Pool = Pool;
  desc.Size = Length;
  desc.FVF = FVF;
  *ppVertexBuffer = ref(new MTLD3D9VertexBuffer(this, desc));
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateIndexBuffer(
    UINT Length, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DIndexBuffer9 **ppIndexBuffer,
    HANDLE *pSharedHandle
) {
  D3D9_STUB_LOG();
  if (ppIndexBuffer)
    *ppIndexBuffer = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateRenderTarget(
    UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality,
    BOOL Lockable, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle
) {
  return CreateRenderTargetEx(
      Width, Height, Format, MultiSample, MultisampleQuality, Lockable, ppSurface, pSharedHandle, 0
  );
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateRenderTargetEx(
    UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality,
    BOOL Lockable, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle, DWORD Usage
) {
  if (!ppSurface)
    return D3DERR_INVALIDCALL;
  *ppSurface = nullptr;
  if (MultiSample != D3DMULTISAMPLE_NONE || pSharedHandle)
    return D3DERR_NOTAVAILABLE;
  MTLD3D9Surface *surface = nullptr;
  HRESULT hr = D3D9CreateGpuSurface(this, Width, Height, Format, Usage | D3DUSAGE_RENDERTARGET, nullptr, &surface);
  if (FAILED(hr))
    return hr;
  *ppSurface = ref(surface);
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateDepthStencilSurface(
    UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality,
    BOOL Discard, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle
) {
  D3D9_STUB_LOG();
  if (ppSurface)
    *ppSurface = nullptr;
  return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateDepthStencilSurfaceEx(
    UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality,
    BOOL Discard, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle, DWORD Usage
) {
  return CreateDepthStencilSurface(
      Width, Height, Format, MultiSample, MultisampleQuality, Discard, ppSurface, pSharedHandle
  );
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateOffscreenPlainSurface(
    UINT Width, UINT Height, D3DFORMAT Format, D3DPOOL Pool, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle
) {
  return CreateOffscreenPlainSurfaceEx(Width, Height, Format, Pool, ppSurface, pSharedHandle, 0);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateOffscreenPlainSurfaceEx(
    UINT Width, UINT Height, D3DFORMAT Format, D3DPOOL Pool, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle,
    DWORD Usage
) {
  if (!ppSurface)
    return D3DERR_INVALIDCALL;
  *ppSurface = nullptr;
  if (Pool != D3DPOOL_SYSTEMMEM && Pool != D3DPOOL_SCRATCH) {
    D3D9_STUB_LOG(); // offscreen plain surfaces in video memory aren't handled yet
    return D3DERR_NOTAVAILABLE;
  }
  D3D9FormatInfo info;
  if (!Width || !Height || pSharedHandle || !D3D9LookupFormat(Format, info))
    return D3DERR_INVALIDCALL;
  D3DSURFACE_DESC desc = {};
  desc.Format = Format;
  desc.Type = D3DRTYPE_SURFACE;
  desc.Usage = Usage;
  desc.Pool = Pool;
  desc.MultiSampleType = D3DMULTISAMPLE_NONE;
  desc.Width = Width;
  desc.Height = Height;
  uint32_t pitch = (Width * info.bytes_per_pixel + 3) & ~3u;
  *ppSurface = ref(new MTLD3D9Surface(this, desc, pitch));
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::UpdateSurface(
    IDirect3DSurface9 *pSourceSurface, const RECT *pSourceRect, IDirect3DSurface9 *pDestinationSurface,
    const POINT *pDestPoint
) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::UpdateTexture(IDirect3DBaseTexture9 *pSourceTexture, IDirect3DBaseTexture9 *pDestinationTexture) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetRenderTargetData(IDirect3DSurface9 *pRenderTarget, IDirect3DSurface9 *pDestSurface) {
  if (!pRenderTarget || !pDestSurface)
    return D3DERR_INVALIDCALL;
  auto src = static_cast<MTLD3D9Surface *>(pRenderTarget);
  auto dst = static_cast<MTLD3D9Surface *>(pDestSurface);
  auto &src_desc = src->desc();
  auto &dst_desc = dst->desc();
  if (!src->texture() || dst->texture() || dst_desc.Pool != D3DPOOL_SYSTEMMEM)
    return D3DERR_INVALIDCALL;
  if (src_desc.Width != dst_desc.Width || src_desc.Height != dst_desc.Height || src_desc.Format != dst_desc.Format)
    return D3DERR_INVALIDCALL;

  D3D9FormatInfo info;
  D3D9LookupFormat(src_desc.Format, info);
  return readTexture(
      src->texture(), src_desc.Width, src_desc.Height, info.bytes_per_pixel,
      [dst](const uint8_t *rows, uint32_t bytes_per_row) {
        for (uint32_t y = 0; y < dst->desc().Height; y++)
          std::memcpy(
              dst->sysmem() + size_t(y) * dst->sysmemPitch(), rows + size_t(y) * bytes_per_row, bytes_per_row
          );
      }
  );
}

HRESULT
MTLD3D9Device::readTexture(
    const Rc<Texture> &texture, uint32_t width, uint32_t height, uint32_t bytes_per_pixel,
    const std::function<void(const uint8_t *rows, uint32_t bytes_per_row)> &use
) {
  uint32_t bytes_per_row = width * bytes_per_pixel;
  uint32_t bytes_total = bytes_per_row * height;

  // Copy into a CPU-visible buffer on the GPU, wait for it, then hand the rows over.
  Rc<Buffer> readback = new Buffer(bytes_total, mtlDevice());
  Flags<BufferAllocationFlag> flags;
#ifdef __i386__
  flags.set(BufferAllocationFlag::CpuPlaced);
#endif
  auto allocation = readback->allocate(flags);
  auto _ = readback->rename(Rc(allocation));

  auto &q = queue();
  q.CurrentChunk()->emitcc([texture, readback, width, height, bytes_per_row,
                            bytes_total](ArgumentEncodingContext &ctx) {
    ctx.startBlitPass();
    auto src_texture = ctx.access(texture, 0u, 0u, ResourceAccess::Read);
    auto [dst_allocation, dst_offset] = ctx.access(readback, 0, bytes_total, ResourceAccess::Write);
    auto &cmd = ctx.encodeBlitCommand<wmtcmd_blit_copy_from_texture_to_buffer>();
    cmd.type = WMTBlitCommandCopyFromTextureToBuffer;
    cmd.src = src_texture;
    cmd.slice = 0;
    cmd.level = 0;
    cmd.origin = {0, 0, 0};
    cmd.size = {width, height, 1};
    cmd.dst = dst_allocation->buffer();
    cmd.offset = dst_offset;
    cmd.bytes_per_row = bytes_per_row;
    cmd.bytes_per_image = bytes_total;
    ctx.endPass();
  });
  waitIdle();

  auto mapped = reinterpret_cast<const uint8_t *>(allocation->mappedMemory(0));
  if (!mapped) {
    ERR("d3d9: read-back buffer isn't CPU visible");
    return D3DERR_DRIVERINTERNALERROR;
  }
  use(mapped, bytes_per_row);
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetFrontBufferData(UINT iSwapChain, IDirect3DSurface9 *pDestSurface) {
  if (iSwapChain != 0 || !swapchain_)
    return D3DERR_INVALIDCALL;
  return swapchain_->GetFrontBufferData(pDestSurface);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::StretchRect(
    IDirect3DSurface9 *pSourceSurface, const RECT *pSourceRect, IDirect3DSurface9 *pDestSurface, const RECT *pDestRect,
    D3DTEXTUREFILTERTYPE Filter
) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ColorFill(IDirect3DSurface9 *pSurface, const RECT *pRect, D3DCOLOR color) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

/* ---- render targets ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9 *pRenderTarget) {
  if (RenderTargetIndex != 0) {
    D3D9_STUB_LOG(); // one render target for now
    return D3DERR_INVALIDCALL;
  }
  auto surface = static_cast<MTLD3D9Surface *>(pRenderTarget);
  if (!surface || !surface->texture() || !(surface->desc().Usage & D3DUSAGE_RENDERTARGET))
    return D3DERR_INVALIDCALL;
  render_target_ = surface;
  auto &desc = surface->desc();
  viewport_ = {0, 0, desc.Width, desc.Height, 0.0f, 1.0f};
  scissor_ = {0, 0, LONG(desc.Width), LONG(desc.Height)};
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9 **ppRenderTarget) {
  if (!ppRenderTarget)
    return D3DERR_INVALIDCALL;
  *ppRenderTarget = nullptr;
  if (RenderTargetIndex != 0 || !render_target_)
    return D3DERR_NOTFOUND;
  *ppRenderTarget = ref(render_target_.ptr());
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetDepthStencilSurface(IDirect3DSurface9 *pNewZStencil) {
  if (pNewZStencil) {
    D3D9_STUB_LOG();
    return D3DERR_INVALIDCALL;
  }
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDepthStencilSurface(IDirect3DSurface9 **ppZStencilSurface) {
  if (!ppZStencilSurface)
    return D3DERR_INVALIDCALL;
  *ppZStencilSurface = nullptr;
  return D3DERR_NOTFOUND;
}

/* ---- scene, clear, draw ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::BeginScene() {
  if (in_scene_)
    return D3DERR_INVALIDCALL;
  in_scene_ = true;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::EndScene() {
  if (!in_scene_)
    return D3DERR_INVALIDCALL;
  in_scene_ = false;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::Clear(DWORD Count, const D3DRECT *pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil) {
  if (Count && !pRects)
    return D3DERR_INVALIDCALL;
  if (Flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL))
    D3D9_STUB_LOG(); // no depth-stencil surfaces yet
  if (!(Flags & D3DCLEAR_TARGET) || !render_target_)
    return D3D_OK;
  if (Count) {
    // Rectangle clears (and clamping to the viewport) aren't handled yet: the
    // whole render target is cleared.
    D3D9_STUB_LOG();
  }

  WMTClearColor color = {
      ((Color >> 16) & 0xff) / 255.0, ((Color >> 8) & 0xff) / 255.0, (Color & 0xff) / 255.0,
      ((Color >> 24) & 0xff) / 255.0
  };
  queue().CurrentChunk()->emitcc([texture = render_target_->texture(), color](ArgumentEncodingContext &ctx) mutable {
    auto view = texture->fullView;
    ctx.clearColor(std::move(texture), view, 1, color);
  });
  return D3D_OK;
}

static bool
VertexCountForPrimitives(D3DPRIMITIVETYPE type, UINT count, UINT &vertices, WMTPrimitiveType &metal_type) {
  switch (type) {
  case D3DPT_POINTLIST:
    vertices = count;
    metal_type = WMTPrimitiveTypePoint;
    return true;
  case D3DPT_LINELIST:
    vertices = count * 2;
    metal_type = WMTPrimitiveTypeLine;
    return true;
  case D3DPT_LINESTRIP:
    vertices = count + 1;
    metal_type = WMTPrimitiveTypeLineStrip;
    return true;
  case D3DPT_TRIANGLELIST:
    vertices = count * 3;
    metal_type = WMTPrimitiveTypeTriangle;
    return true;
  case D3DPT_TRIANGLESTRIP:
    vertices = count + 2;
    metal_type = WMTPrimitiveTypeTriangleStrip;
    return true;
  default:
    // D3DPT_TRIANGLEFAN has no Metal equivalent and needs an index buffer.
    return false;
  }
}

HRESULT
MTLD3D9Device::drawPretransformed(
    D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT PrimitiveCount, const Rc<Buffer> &buffer, UINT offset,
    UINT stride
) {
  UINT vertex_count;
  WMTPrimitiveType metal_type;
  if (!VertexCountForPrimitives(PrimitiveType, PrimitiveCount, vertex_count, metal_type)) {
    D3D9_STUB_LOG();
    return D3D_OK;
  }
  if (!render_target_)
    return D3DERR_INVALIDCALL;

  auto texture = render_target_->texture();
  auto pso = fixed_function_->pretransformedPipeline(texture->pixelFormat());
  if (!pso)
    return D3DERR_DRIVERINTERNALERROR;

  D3D9FFPretransformedParams params = {};
  params.render_target_width = float(texture->width());
  params.render_target_height = float(texture->height());
  params.stride = stride;

  uint64_t vertex_offset = uint64_t(offset) + uint64_t(StartVertex) * stride;
  uint32_t vertex_bytes = vertex_count * stride;

  queue().CurrentChunk()->emitcc([texture, buffer, pso = WMT::Reference<WMT::RenderPipelineState>(pso), params,
                                  vertex_offset, vertex_bytes, vertex_count,
                                  metal_type](ArgumentEncodingContext &ctx) mutable {
    // the parameters live in the pass's argument buffer, since there is no
    // setVertexBytes render command
    auto &info = *ctx.startRenderPass(0, 0, 1, sizeof(params));
    auto &color = info.colors[0];
    color.attachment = ctx.access<PipelineStage::Pixel>(texture, texture->fullView, ResourceAccess::ReadWrite);
    color.depth_plane = 0;
    color.load_action = WMTLoadActionLoad;
    color.store_action = WMTStoreActionStore;
    info.render_target_width = texture->width();
    info.render_target_height = texture->height();
    info.render_target_array_length = 0;
    info.default_raster_sample_count = 1;
    info.tile_barrier_pso_key.color_formats[0] = texture->pixelFormat();
    info.tile_barrier_pso_key.raster_sample_count = 1;

    auto [allocation, sub_offset] =
        ctx.access<PipelineStage::Vertex>(buffer, unsigned(vertex_offset), vertex_bytes, ResourceAccess::Read);

    auto &setpso = ctx.encodeRenderCommand<wmtcmd_render_setpso>();
    setpso.type = WMTRenderCommandSetPSO;
    setpso.pso = pso;

    auto &setvp = ctx.encodeRenderCommand<wmtcmd_render_setviewport>();
    setvp.type = WMTRenderCommandSetViewport;
    setvp.viewport = {0.0, 0.0, (double)texture->width(), (double)texture->height(), 0.0, 1.0};

    auto &setbuf = ctx.encodeRenderCommand<wmtcmd_render_setbuffer>();
    setbuf.type = WMTRenderCommandSetVertexBuffer;
    setbuf.buffer = allocation->buffer();
    setbuf.offset = sub_offset + vertex_offset;
    setbuf.index = kD3D9FFVertexDataIndex;

    std::memcpy(ctx.getMappedArgumentBuffer<D3D9FFPretransformedParams>(0), &params, sizeof(params));
    auto &setparams = ctx.encodeRenderCommand<wmtcmd_render_setbuffer>();
    setparams.type = WMTRenderCommandSetVertexBuffer;
    setparams.buffer = ctx.getFinalArgumentBuffer();
    setparams.offset = ctx.getFinalArgumentBufferOffset(0);
    setparams.index = kD3D9FFParamsIndex;

    auto &draw = ctx.encodeRenderCommand<wmtcmd_render_draw>();
    draw.type = WMTRenderCommandDraw;
    draw.primitive_type = metal_type;
    draw.vertex_start = 0;
    draw.vertex_count = vertex_count;
    draw.base_instance = 0;
    draw.instance_count = 1;

    ctx.endPass();
  });
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawPrimitive(D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT PrimitiveCount) {
  if (!PrimitiveCount)
    return D3D_OK;
  if (!D3D9FixedFunction::supportsFVF(fvf_) || !stream0_ || !stream0_stride_) {
    D3D9_STUB_LOG(); // only pre-transformed, untextured FVF draws for now
    return D3D_OK;
  }
  auto result = drawPretransformed(
      PrimitiveType, StartVertex, PrimitiveCount, stream0_->buffer(), stream0_offset_, stream0_stride_
  );
  stream0_->markUsed(queue().CurrentSeqId());
  return result;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawIndexedPrimitive(
    D3DPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT MinVertexIndex, UINT NumVertices, UINT startIndex,
    UINT primCount
) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawPrimitiveUP(
    D3DPRIMITIVETYPE PrimitiveType, UINT PrimitiveCount, const void *pVertexStreamZeroData, UINT VertexStreamZeroStride
) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawIndexedPrimitiveUP(
    D3DPRIMITIVETYPE PrimitiveType, UINT MinVertexIndex, UINT NumVertices, UINT PrimitiveCount, const void *pIndexData,
    D3DFORMAT IndexDataFormat, const void *pVertexStreamZeroData, UINT VertexStreamZeroStride
) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ProcessVertices(
    UINT SrcStartIndex, UINT DestIndex, UINT VertexCount, IDirect3DVertexBuffer9 *pDestBuffer,
    IDirect3DVertexDeclaration9 *pVertexDecl, DWORD Flags
) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

/* ---- fixed-function state (stored, not applied yet except where noted) ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX *pMatrix) {
  if (!pMatrix || unsigned(State) >= std::size(transforms_))
    return D3DERR_INVALIDCALL;
  transforms_[State] = *pMatrix;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetTransform(D3DTRANSFORMSTATETYPE State, D3DMATRIX *pMatrix) {
  if (!pMatrix || unsigned(State) >= std::size(transforms_))
    return D3DERR_INVALIDCALL;
  *pMatrix = transforms_[State];
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::MultiplyTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX *pMatrix) {
  if (!pMatrix || unsigned(State) >= std::size(transforms_))
    return D3DERR_INVALIDCALL;
  D3DMATRIX a = transforms_[State], r;
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++)
      r.m[i][j] = pMatrix->m[i][0] * a.m[0][j] + pMatrix->m[i][1] * a.m[1][j] + pMatrix->m[i][2] * a.m[2][j] +
                  pMatrix->m[i][3] * a.m[3][j];
  transforms_[State] = r;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetViewport(const D3DVIEWPORT9 *pViewport) {
  if (!pViewport)
    return D3DERR_INVALIDCALL;
  viewport_ = *pViewport; // pre-transformed draws ignore it
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetViewport(D3DVIEWPORT9 *pViewport) {
  if (!pViewport)
    return D3DERR_INVALIDCALL;
  *pViewport = viewport_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetMaterial(const D3DMATERIAL9 *pMaterial) {
  if (!pMaterial)
    return D3DERR_INVALIDCALL;
  material_ = *pMaterial;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetMaterial(D3DMATERIAL9 *pMaterial) {
  if (!pMaterial)
    return D3DERR_INVALIDCALL;
  *pMaterial = material_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetLight(DWORD Index, const D3DLIGHT9 *pLight) {
  D3D9_STUB_LOG();
  return pLight ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetLight(DWORD Index, D3DLIGHT9 *pLight) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::LightEnable(DWORD Index, BOOL Enable) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetLightEnable(DWORD Index, BOOL *pEnable) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetClipPlane(DWORD Index, const float *pPlane) {
  D3D9_STUB_LOG();
  return pPlane ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetClipPlane(DWORD Index, float *pPlane) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetRenderState(D3DRENDERSTATETYPE State, DWORD Value) {
  if (unsigned(State) >= kD3D9RenderStateCount)
    return D3DERR_INVALIDCALL;
  render_states_[State] = Value; // stored only: no render state is applied yet
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetRenderState(D3DRENDERSTATETYPE State, DWORD *pValue) {
  if (!pValue || unsigned(State) >= kD3D9RenderStateCount)
    return D3DERR_INVALIDCALL;
  *pValue = render_states_[State];
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateStateBlock(D3DSTATEBLOCKTYPE Type, IDirect3DStateBlock9 **ppSB) {
  D3D9_STUB_LOG();
  if (ppSB)
    *ppSB = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::BeginStateBlock() {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::EndStateBlock(IDirect3DStateBlock9 **ppSB) {
  D3D9_STUB_LOG();
  if (ppSB)
    *ppSB = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetClipStatus(const D3DCLIPSTATUS9 *pClipStatus) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetClipStatus(D3DCLIPSTATUS9 *pClipStatus) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetTexture(DWORD Stage, IDirect3DBaseTexture9 **ppTexture) {
  if (!ppTexture)
    return D3DERR_INVALIDCALL;
  *ppTexture = nullptr; // no textures yet
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetTexture(DWORD Stage, IDirect3DBaseTexture9 *pTexture) {
  if (pTexture) {
    D3D9_STUB_LOG();
    return D3DERR_INVALIDCALL;
  }
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD *pValue) {
  if (!pValue || Stage >= kD3D9TextureStageCount || unsigned(Type) >= kD3D9TextureStageStateCount)
    return D3DERR_INVALIDCALL;
  *pValue = texture_stage_states_[Stage][Type];
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD Value) {
  if (Stage >= kD3D9TextureStageCount || unsigned(Type) >= kD3D9TextureStageStateCount)
    return D3DERR_INVALIDCALL;
  texture_stage_states_[Stage][Type] = Value;
  return D3D_OK;
}

static int
SamplerIndex(DWORD sampler) {
  if (sampler < 16)
    return sampler;
  if (sampler == D3DDMAPSAMPLER)
    return 16;
  if (sampler >= D3DVERTEXTEXTURESAMPLER0 && sampler <= D3DVERTEXTEXTURESAMPLER3)
    return 17 + (sampler - D3DVERTEXTEXTURESAMPLER0);
  return -1;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD *pValue) {
  int index = SamplerIndex(Sampler);
  if (!pValue || index < 0 || unsigned(Type) >= kD3D9SamplerStateCount)
    return D3DERR_INVALIDCALL;
  *pValue = sampler_states_[index][Type];
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD Value) {
  int index = SamplerIndex(Sampler);
  if (index < 0 || unsigned(Type) >= kD3D9SamplerStateCount)
    return D3DERR_INVALIDCALL;
  sampler_states_[index][Type] = Value;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ValidateDevice(DWORD *pNumPasses) {
  if (pNumPasses)
    *pNumPasses = 1;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPaletteEntries(UINT PaletteNumber, const PALETTEENTRY *pEntries) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPaletteEntries(UINT PaletteNumber, PALETTEENTRY *pEntries) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetCurrentTexturePalette(UINT PaletteNumber) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetCurrentTexturePalette(UINT *PaletteNumber) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetScissorRect(const RECT *pRect) {
  if (!pRect)
    return D3DERR_INVALIDCALL;
  scissor_ = *pRect; // stored only
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetScissorRect(RECT *pRect) {
  if (!pRect)
    return D3DERR_INVALIDCALL;
  *pRect = scissor_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetSoftwareVertexProcessing(BOOL bSoftware) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

BOOL STDMETHODCALLTYPE
MTLD3D9Device::GetSoftwareVertexProcessing() {
  return FALSE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetNPatchMode(float nSegments) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

float STDMETHODCALLTYPE
MTLD3D9Device::GetNPatchMode() {
  return 0.0f;
}

/* ---- vertex input ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateVertexDeclaration(const D3DVERTEXELEMENT9 *pVertexElements, IDirect3DVertexDeclaration9 **ppDecl) {
  D3D9_STUB_LOG();
  if (ppDecl)
    *ppDecl = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexDeclaration(IDirect3DVertexDeclaration9 *pDecl) {
  if (pDecl) {
    D3D9_STUB_LOG();
    return D3DERR_INVALIDCALL;
  }
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexDeclaration(IDirect3DVertexDeclaration9 **ppDecl) {
  if (!ppDecl)
    return D3DERR_INVALIDCALL;
  *ppDecl = nullptr;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetFVF(DWORD FVF) {
  fvf_ = FVF;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetFVF(DWORD *pFVF) {
  if (!pFVF)
    return D3DERR_INVALIDCALL;
  *pFVF = fvf_;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetStreamSource(UINT StreamNumber, IDirect3DVertexBuffer9 *pStreamData, UINT OffsetInBytes, UINT Stride) {
  if (StreamNumber >= 16)
    return D3DERR_INVALIDCALL;
  if (StreamNumber != 0) {
    D3D9_STUB_LOG(); // stream 0 only for now
    return D3D_OK;
  }
  stream0_ = static_cast<MTLD3D9VertexBuffer *>(pStreamData);
  stream0_offset_ = OffsetInBytes;
  stream0_stride_ = Stride;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetStreamSource(UINT StreamNumber, IDirect3DVertexBuffer9 **ppStreamData, UINT *pOffsetInBytes, UINT *pStride) {
  if (!ppStreamData || !pOffsetInBytes || !pStride || StreamNumber >= 16)
    return D3DERR_INVALIDCALL;
  *ppStreamData = nullptr;
  *pOffsetInBytes = 0;
  *pStride = 0;
  if (StreamNumber == 0 && stream0_) {
    *ppStreamData = ref(stream0_.ptr());
    *pOffsetInBytes = stream0_offset_;
    *pStride = stream0_stride_;
  }
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetStreamSourceFreq(UINT StreamNumber, UINT Setting) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetStreamSourceFreq(UINT StreamNumber, UINT *pSetting) {
  if (!pSetting)
    return D3DERR_INVALIDCALL;
  *pSetting = 1;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetIndices(IDirect3DIndexBuffer9 *pIndexData) {
  if (pIndexData) {
    D3D9_STUB_LOG();
    return D3DERR_INVALIDCALL;
  }
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetIndices(IDirect3DIndexBuffer9 **ppIndexData) {
  if (!ppIndexData)
    return D3DERR_INVALIDCALL;
  *ppIndexData = nullptr;
  return D3D_OK;
}

/* ---- shaders (not supported yet) ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateVertexShader(const DWORD *pFunction, IDirect3DVertexShader9 **ppShader) {
  D3D9_STUB_LOG();
  if (ppShader)
    *ppShader = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexShader(IDirect3DVertexShader9 *pShader) {
  if (pShader) {
    D3D9_STUB_LOG();
    return D3DERR_INVALIDCALL;
  }
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexShader(IDirect3DVertexShader9 **ppShader) {
  if (!ppShader)
    return D3DERR_INVALIDCALL;
  *ppShader = nullptr;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexShaderConstantF(UINT StartRegister, const float *pConstantData, UINT Vector4fCount) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexShaderConstantF(UINT StartRegister, float *pConstantData, UINT Vector4fCount) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexShaderConstantI(UINT StartRegister, const int *pConstantData, UINT Vector4iCount) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexShaderConstantI(UINT StartRegister, int *pConstantData, UINT Vector4iCount) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexShaderConstantB(UINT StartRegister, const BOOL *pConstantData, UINT BoolCount) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexShaderConstantB(UINT StartRegister, BOOL *pConstantData, UINT BoolCount) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreatePixelShader(const DWORD *pFunction, IDirect3DPixelShader9 **ppShader) {
  D3D9_STUB_LOG();
  if (ppShader)
    *ppShader = nullptr;
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPixelShader(IDirect3DPixelShader9 *pShader) {
  if (pShader) {
    D3D9_STUB_LOG();
    return D3DERR_INVALIDCALL;
  }
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPixelShader(IDirect3DPixelShader9 **ppShader) {
  if (!ppShader)
    return D3DERR_INVALIDCALL;
  *ppShader = nullptr;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPixelShaderConstantF(UINT StartRegister, const float *pConstantData, UINT Vector4fCount) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPixelShaderConstantF(UINT StartRegister, float *pConstantData, UINT Vector4fCount) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPixelShaderConstantI(UINT StartRegister, const int *pConstantData, UINT Vector4iCount) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPixelShaderConstantI(UINT StartRegister, int *pConstantData, UINT Vector4iCount) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPixelShaderConstantB(UINT StartRegister, const BOOL *pConstantData, UINT BoolCount) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPixelShaderConstantB(UINT StartRegister, BOOL *pConstantData, UINT BoolCount) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

/* ---- patches, queries ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawRectPatch(UINT Handle, const float *pNumSegs, const D3DRECTPATCH_INFO *pRectPatchInfo) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawTriPatch(UINT Handle, const float *pNumSegs, const D3DTRIPATCH_INFO *pTriPatchInfo) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DeletePatch(UINT Handle) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateQuery(D3DQUERYTYPE Type, IDirect3DQuery9 **ppQuery) {
  D3D9_STUB_LOG();
  if (ppQuery)
    *ppQuery = nullptr;
  return D3DERR_NOTAVAILABLE;
}

/* ---- IDirect3DDevice9Ex ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetConvolutionMonoKernel(UINT width, UINT height, float *rows, float *columns) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ComposeRects(
    IDirect3DSurface9 *pSrc, IDirect3DSurface9 *pDst, IDirect3DVertexBuffer9 *pSrcRectDescs, UINT NumRects,
    IDirect3DVertexBuffer9 *pDstRectDescs, D3DCOMPOSERECTSOP Operation, int Xoffset, int Yoffset
) {
  D3D9_STUB_LOG();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetGPUThreadPriority(INT *pPriority) {
  if (!pPriority)
    return D3DERR_INVALIDCALL;
  *pPriority = 0;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetGPUThreadPriority(INT Priority) {
  return (Priority < -7 || Priority > 7) ? D3DERR_INVALIDCALL : D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::WaitForVBlank(UINT iSwapChain) {
  return iSwapChain == 0 ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CheckResourceResidency(IDirect3DResource9 **pResourceArray, UINT32 NumResources) {
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetMaximumFrameLatency(UINT MaxLatency) {
  if (MaxLatency > 20)
    return D3DERR_INVALIDCALL;
  queue().SetMaxLatency(MaxLatency ? MaxLatency : 3);
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetMaximumFrameLatency(UINT *pMaxLatency) {
  if (!pMaxLatency)
    return D3DERR_INVALIDCALL;
  *pMaxLatency = queue().GetMaxLatency();
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CheckDeviceState(HWND hDestinationWindow) {
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ResetEx(D3DPRESENT_PARAMETERS *pPresentationParameters, D3DDISPLAYMODEEX *pFullscreenDisplayMode) {
  D3D9_STUB_LOG();
  return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDisplayModeEx(UINT iSwapChain, D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) {
  if (iSwapChain != 0)
    return D3DERR_INVALIDCALL;
  return parent_->GetAdapterDisplayModeEx(0, pMode, pRotation);
}

} // namespace dxmt

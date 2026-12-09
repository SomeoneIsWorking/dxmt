#include "d3d9_device.hpp"
#include "d3d9_math.hpp"
#include <cstring>

namespace dxmt {

namespace {

// Texture and sampler slots: 16 pixel samplers, the displacement map sampler, 4 vertex samplers.
bool
SamplerSlot(DWORD sampler, unsigned &slot) {
  if (sampler < 16)
    slot = sampler;
  else if (sampler >= D3DDMAPSAMPLER && sampler <= D3DVERTEXTEXTURESAMPLER3)
    slot = kD3D9VertexSamplerSlot - 1 + (sampler - D3DDMAPSAMPLER);
  else
    return false;
  return true;
}

D3DLIGHT9
DefaultLight() {
  D3DLIGHT9 light = {};
  light.Type = D3DLIGHT_DIRECTIONAL;
  light.Diffuse = {1.0f, 1.0f, 1.0f, 0.0f};
  light.Direction = {0.0f, 0.0f, 1.0f};
  return light;
}

} // namespace

/* ---- targets ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9 *pRenderTarget) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetRenderTarget", 0, this, [&]() -> HRESULT {
    auto surface = static_cast<MTLD3D9Surface *>(pRenderTarget);
    if (RenderTargetIndex != 0) {
      // One color target: unbinding the others is all that can succeed.
      return surface || RenderTargetIndex >= 4 ? D3DERR_INVALIDCALL : D3D_OK;
    }
    if (!surface || !surface->texture() || surface->image()->format().depth)
      return D3DERR_INVALIDCALL;
    render_target_ = surface;
    state_.viewport = {0, 0, surface->width(), surface->height(), 0.0f, 1.0f};
    state_.scissor = {0, 0, LONG(surface->width()), LONG(surface->height())};
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9 **ppRenderTarget) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetRenderTarget", 0, this, [&]() -> HRESULT {
    if (!ppRenderTarget)
      return D3DERR_INVALIDCALL;
    *ppRenderTarget = nullptr;
    if (RenderTargetIndex >= 4)
      return D3DERR_INVALIDCALL;
    if (RenderTargetIndex != 0 || !render_target_)
      return D3DERR_NOTFOUND;
    *ppRenderTarget = ref(render_target_.ptr());
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetDepthStencilSurface(IDirect3DSurface9 *pNewZStencil) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetDepthStencilSurface", 0, this, [&]() -> HRESULT {
    auto surface = static_cast<MTLD3D9Surface *>(pNewZStencil);
    if (surface && (!surface->texture() || !surface->image()->format().depth))
      return D3DERR_INVALIDCALL;
    depth_stencil_ = surface;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetDepthStencilSurface(IDirect3DSurface9 **ppZStencilSurface) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetDepthStencilSurface", 0, this, [&]() -> HRESULT {
    if (!ppZStencilSurface)
      return D3DERR_INVALIDCALL;
    *ppZStencilSurface = nullptr;
    if (!depth_stencil_)
      return D3DERR_NOTFOUND;
    *ppZStencilSurface = ref(depth_stencil_.ptr());
    return D3D_OK;
  });
}

/* ---- transforms, viewport, material, lights, clip planes ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX *pMatrix) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetTransform", 0, this, [&]() -> HRESULT {
    if (!pMatrix || unsigned(State) >= kD3D9TransformCount)
      return D3DERR_INVALIDCALL;
    writeState().transforms[State] = *pMatrix;
    if (auto mask = recordMask())
      mask->transforms.set(State);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetTransform(D3DTRANSFORMSTATETYPE State, D3DMATRIX *pMatrix) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetTransform", 0, this, [&]() -> HRESULT {
    if (!pMatrix || unsigned(State) >= kD3D9TransformCount)
      return D3DERR_INVALIDCALL;
    *pMatrix = state_.transforms[State];
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::MultiplyTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX *pMatrix) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "MultiplyTransform", 0, this, [&]() -> HRESULT {
    if (!pMatrix || unsigned(State) >= kD3D9TransformCount)
      return D3DERR_INVALIDCALL;
    auto &current = writeState().transforms[State];
    current = D3D9Multiply(*pMatrix, current);
    if (auto mask = recordMask())
      mask->transforms.set(State);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetViewport(const D3DVIEWPORT9 *pViewport) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetViewport", 0, this, [&]() -> HRESULT {
    if (!pViewport)
      return D3DERR_INVALIDCALL;
    writeState().viewport = *pViewport;
    if (auto mask = recordMask())
      mask->viewport = true;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetViewport(D3DVIEWPORT9 *pViewport) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetViewport", 0, this, [&]() -> HRESULT {
    if (!pViewport)
      return D3DERR_INVALIDCALL;
    *pViewport = state_.viewport;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetMaterial(const D3DMATERIAL9 *pMaterial) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetMaterial", 0, this, [&]() -> HRESULT {
    if (!pMaterial)
      return D3DERR_INVALIDCALL;
    writeState().material = *pMaterial;
    if (auto mask = recordMask())
      mask->material = true;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetMaterial(D3DMATERIAL9 *pMaterial) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetMaterial", 0, this, [&]() -> HRESULT {
    if (!pMaterial)
      return D3DERR_INVALIDCALL;
    *pMaterial = state_.material;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetLight(DWORD Index, const D3DLIGHT9 *pLight) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetLight", 0, this, [&]() -> HRESULT {
    if (!pLight || pLight->Type < D3DLIGHT_POINT || pLight->Type > D3DLIGHT_DIRECTIONAL)
      return D3DERR_INVALIDCALL;
    auto &lights = writeState().lights;
    auto it = lights.find(Index);
    if (it == lights.end())
      lights[Index] = {*pLight, false};
    else
      it->second.light = *pLight;
    if (auto mask = recordMask())
      mask->lights.insert(Index);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetLight(DWORD Index, D3DLIGHT9 *pLight) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetLight", 0, this, [&]() -> HRESULT {
    if (!pLight)
      return D3DERR_INVALIDCALL;
    auto it = state_.lights.find(Index);
    if (it == state_.lights.end())
      return D3DERR_INVALIDCALL;
    *pLight = it->second.light;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::LightEnable(DWORD Index, BOOL Enable) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "LightEnable", 0, this, [&]() -> HRESULT {
    auto &lights = writeState().lights;
    auto it = lights.find(Index);
    if (it == lights.end())
      it = lights.emplace(Index, D3D9Light{DefaultLight(), false}).first;
    it->second.enabled = Enable;
    if (auto mask = recordMask())
      mask->lights.insert(Index);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetLightEnable(DWORD Index, BOOL *pEnable) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetLightEnable", 0, this, [&]() -> HRESULT {
    if (!pEnable)
      return D3DERR_INVALIDCALL;
    auto it = state_.lights.find(Index);
    if (it == state_.lights.end())
      return D3DERR_INVALIDCALL;
    // D3D9 reports an enabled light as 128, not TRUE.
    *pEnable = it->second.enabled ? 128 : 0;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetClipPlane(DWORD Index, const float *pPlane) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetClipPlane", 0, this, [&]() -> HRESULT {
    if (!pPlane || Index >= kD3D9ClipPlaneCount)
      return D3DERR_INVALIDCALL;
    std::memcpy(writeState().clip_planes[Index], pPlane, sizeof(float) * 4);
    if (auto mask = recordMask())
      mask->clip_planes.set(Index);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetClipPlane(DWORD Index, float *pPlane) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetClipPlane", 0, this, [&]() -> HRESULT {
    if (!pPlane || Index >= kD3D9ClipPlaneCount)
      return D3DERR_INVALIDCALL;
    std::memcpy(pPlane, state_.clip_planes[Index], sizeof(float) * 4);
    return D3D_OK;
  });
}

/* ---- render, texture stage and sampler states ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetRenderState(D3DRENDERSTATETYPE State, DWORD Value) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetRenderState", 0, this, [&]() -> HRESULT {
    if (unsigned(State) >= kD3D9RenderStateCount)
      return D3DERR_INVALIDCALL;
    writeState().render_states[State] = Value;
    if (auto mask = recordMask())
      mask->render_states.set(State);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetRenderState(D3DRENDERSTATETYPE State, DWORD *pValue) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetRenderState", 0, this, [&]() -> HRESULT {
    if (!pValue || unsigned(State) >= kD3D9RenderStateCount)
      return D3DERR_INVALIDCALL;
    *pValue = state_.render_states[State];
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD *pValue) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetTextureStageState", 0, this, [&]() -> HRESULT {
    if (!pValue || Stage >= kD3D9TextureStageCount || unsigned(Type) >= kD3D9TextureStageStateCount)
      return D3DERR_INVALIDCALL;
    *pValue = state_.texture_stage_states[Stage][Type];
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD Value) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetTextureStageState", 0, this, [&]() -> HRESULT {
    if (Stage >= kD3D9TextureStageCount || unsigned(Type) >= kD3D9TextureStageStateCount)
      return D3DERR_INVALIDCALL;
    writeState().texture_stage_states[Stage][Type] = Value;
    if (auto mask = recordMask())
      mask->texture_stage_states[Stage].set(Type);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD *pValue) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetSamplerState", 0, this, [&]() -> HRESULT {
    unsigned slot;
    if (!pValue || !SamplerSlot(Sampler, slot) || unsigned(Type) >= kD3D9SamplerStateCount)
      return D3DERR_INVALIDCALL;
    *pValue = state_.sampler_states[slot][Type];
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD Value) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetSamplerState", 0, this, [&]() -> HRESULT {
    unsigned slot;
    if (!SamplerSlot(Sampler, slot) || unsigned(Type) >= kD3D9SamplerStateCount)
      return D3DERR_INVALIDCALL;
    writeState().sampler_states[slot][Type] = Value;
    if (auto mask = recordMask())
      mask->sampler_states[slot].set(Type);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetTexture(DWORD Stage, IDirect3DBaseTexture9 **ppTexture) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetTexture", 0, this, [&]() -> HRESULT {
    unsigned slot;
    if (!ppTexture || !SamplerSlot(Stage, slot))
      return D3DERR_INVALIDCALL;
    *ppTexture = state_.textures[slot].iface();
    if (*ppTexture)
      (*ppTexture)->AddRef();
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetTexture(DWORD Stage, IDirect3DBaseTexture9 *pTexture) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetTexture", 0, this, [&]() -> HRESULT {
    unsigned slot;
    if (!SamplerSlot(Stage, slot))
      return D3DERR_INVALIDCALL;
    auto texture = pTexture ? D3D9GetTexture(pTexture) : nullptr;
    if (pTexture && !texture)
      return D3DERR_INVALIDCALL;
    writeState().textures[slot].reset(texture, pTexture);
    if (auto mask = recordMask())
      mask->textures.set(slot);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ValidateDevice(DWORD *pNumPasses) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "ValidateDevice", 0, this, [&]() -> HRESULT {
    if (!pNumPasses)
      return D3DERR_INVALIDCALL;
    *pNumPasses = 1;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetScissorRect(const RECT *pRect) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetScissorRect", 0, this, [&]() -> HRESULT {
    if (!pRect)
      return D3DERR_INVALIDCALL;
    writeState().scissor = *pRect;
    if (auto mask = recordMask())
      mask->scissor = true;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetScissorRect(RECT *pRect) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetScissorRect", 0, this, [&]() -> HRESULT {
    if (!pRect)
      return D3DERR_INVALIDCALL;
    *pRect = state_.scissor;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetClipStatus(const D3DCLIPSTATUS9 *pClipStatus) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetClipStatus", 0, this, [&]() -> HRESULT {
    return pClipStatus ? D3D_OK : D3DERR_INVALIDCALL;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetClipStatus(D3DCLIPSTATUS9 *pClipStatus) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetClipStatus", 0, this, [&]() -> HRESULT {
    if (!pClipStatus)
      return D3DERR_INVALIDCALL;
    *pClipStatus = {};
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetSoftwareVertexProcessing(BOOL bSoftware) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetSoftwareVertexProcessing", 0, this, [&]() -> HRESULT {
    return bSoftware && !(behavior_flags_ & D3DCREATE_MIXED_VERTEXPROCESSING) ? D3DERR_INVALIDCALL : D3D_OK;
  });
}

BOOL STDMETHODCALLTYPE
MTLD3D9Device::GetSoftwareVertexProcessing() {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetSoftwareVertexProcessing", 0, this, [&]() -> BOOL {
    return FALSE;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetNPatchMode(float nSegments) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetNPatchMode", 0, this, [&]() -> HRESULT {
    if (nSegments > 0.0f)
      D3D9_STUB_LOG("IDirect3DDevice9::SetNPatchMode");
    return D3D_OK;
  });
}

float STDMETHODCALLTYPE
MTLD3D9Device::GetNPatchMode() {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetNPatchMode", 0, this, [&]() -> float {
    return 0.0f;
  });
}

/* ---- palettes ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPaletteEntries(UINT PaletteNumber, const PALETTEENTRY *pEntries) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetPaletteEntries", 0, this, [&]() -> HRESULT {
    if (!pEntries || PaletteNumber > 0xffff)
      return D3DERR_INVALIDCALL;
    if (PaletteNumber >= palettes_.size())
      palettes_.resize(PaletteNumber + 1);
    std::memcpy(palettes_[PaletteNumber].data(), pEntries, sizeof(PALETTEENTRY) * 256);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPaletteEntries(UINT PaletteNumber, PALETTEENTRY *pEntries) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetPaletteEntries", 0, this, [&]() -> HRESULT {
    if (!pEntries || PaletteNumber >= palettes_.size())
      return D3DERR_INVALIDCALL;
    std::memcpy(pEntries, palettes_[PaletteNumber].data(), sizeof(PALETTEENTRY) * 256);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetCurrentTexturePalette(UINT PaletteNumber) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetCurrentTexturePalette", 0, this, [&]() -> HRESULT {
    if (PaletteNumber >= palettes_.size())
      return D3DERR_INVALIDCALL;
    current_palette_ = PaletteNumber;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetCurrentTexturePalette(UINT *PaletteNumber) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetCurrentTexturePalette", 0, this, [&]() -> HRESULT {
    if (!PaletteNumber)
      return D3DERR_INVALIDCALL;
    *PaletteNumber = current_palette_;
    return D3D_OK;
  });
}

/* ---- vertex input ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexDeclaration(IDirect3DVertexDeclaration9 *pDecl) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetVertexDeclaration", 0, this, [&]() -> HRESULT {
    auto decl = static_cast<MTLD3D9VertexDeclaration *>(pDecl);
    auto &state = writeState();
    state.declaration = decl;
    state.fvf = decl ? decl->fvf() : 0;
    if (auto mask = recordMask())
      mask->declaration = true;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexDeclaration(IDirect3DVertexDeclaration9 **ppDecl) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetVertexDeclaration", 0, this, [&]() -> HRESULT {
    if (!ppDecl)
      return D3DERR_INVALIDCALL;
    *ppDecl = state_.declaration.ptr() ? ref(state_.declaration.ptr()) : nullptr;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetFVF(DWORD FVF) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetFVF", 0, this, [&]() -> HRESULT {
    // SetFVF(0) leaves the declaration alone.
    if (!FVF)
      return D3D_OK;
    auto decl = declarationForFVF(FVF);
    if (!decl)
      return D3DERR_INVALIDCALL;
    auto &state = writeState();
    state.declaration = decl;
    state.fvf = FVF;
    if (auto mask = recordMask())
      mask->declaration = true;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetFVF(DWORD *pFVF) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetFVF", 0, this, [&]() -> HRESULT {
    if (!pFVF)
      return D3DERR_INVALIDCALL;
    *pFVF = state_.fvf;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetStreamSource(
    UINT StreamNumber, IDirect3DVertexBuffer9 *pStreamData, UINT OffsetInBytes, UINT Stride
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetStreamSource", 0, this, [&]() -> HRESULT {
    if (StreamNumber >= kD3D9StreamCount)
      return D3DERR_INVALIDCALL;
    auto &stream = writeState().streams[StreamNumber];
    stream.buffer = static_cast<MTLD3D9VertexBuffer *>(pStreamData);
    stream.offset = OffsetInBytes;
    stream.stride = Stride;
    if (auto mask = recordMask())
      mask->streams.set(StreamNumber);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetStreamSource(
    UINT StreamNumber, IDirect3DVertexBuffer9 **ppStreamData, UINT *pOffsetInBytes, UINT *pStride
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetStreamSource", 0, this, [&]() -> HRESULT {
    if (StreamNumber >= kD3D9StreamCount || !ppStreamData || !pOffsetInBytes || !pStride)
      return D3DERR_INVALIDCALL;
    auto &stream = state_.streams[StreamNumber];
    *ppStreamData = stream.buffer.ptr() ? ref(stream.buffer.ptr()) : nullptr;
    *pOffsetInBytes = stream.offset;
    *pStride = stream.stride;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetStreamSourceFreq(UINT StreamNumber, UINT Setting) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetStreamSourceFreq", 0, this, [&]() -> HRESULT {
    if (StreamNumber >= kD3D9StreamCount)
      return D3DERR_INVALIDCALL;
    writeState().streams[StreamNumber].frequency = Setting;
    if (auto mask = recordMask())
      mask->stream_frequencies.set(StreamNumber);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetStreamSourceFreq(UINT StreamNumber, UINT *pSetting) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetStreamSourceFreq", 0, this, [&]() -> HRESULT {
    if (StreamNumber >= kD3D9StreamCount || !pSetting)
      return D3DERR_INVALIDCALL;
    *pSetting = state_.streams[StreamNumber].frequency;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetIndices(IDirect3DIndexBuffer9 *pIndexData) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetIndices", 0, this, [&]() -> HRESULT {
    writeState().indices = static_cast<MTLD3D9IndexBuffer *>(pIndexData);
    if (auto mask = recordMask())
      mask->indices = true;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetIndices(IDirect3DIndexBuffer9 **ppIndexData) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetIndices", 0, this, [&]() -> HRESULT {
    if (!ppIndexData)
      return D3DERR_INVALIDCALL;
    *ppIndexData = state_.indices.ptr() ? ref(state_.indices.ptr()) : nullptr;
    return D3D_OK;
  });
}

/* ---- state blocks ---- */

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateStateBlock(D3DSTATEBLOCKTYPE Type, IDirect3DStateBlock9 **ppSB) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateStateBlock", 0, this, [&]() -> HRESULT {
    if (!ppSB)
      return D3DERR_INVALIDCALL;
    *ppSB = nullptr;
    if (recording_ || (Type != D3DSBT_ALL && Type != D3DSBT_PIXELSTATE && Type != D3DSBT_VERTEXSTATE))
      return D3DERR_INVALIDCALL;
    auto block = new MTLD3D9StateBlock(this, D3D9StateMask::forType(Type));
    *ppSB = ref(block);
    block->Capture();
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::BeginStateBlock() {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "BeginStateBlock", 0, this, [&]() -> HRESULT {
    if (recording_)
      return D3DERR_INVALIDCALL;
    recording_ = new MTLD3D9StateBlock(this, D3D9StateMask{});
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::EndStateBlock(IDirect3DStateBlock9 **ppSB) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "EndStateBlock", 0, this, [&]() -> HRESULT {
    if (!ppSB || !recording_)
      return D3DERR_INVALIDCALL;
    *ppSB = ref(recording_.ptr());
    recording_ = nullptr;
    return D3D_OK;
  });
}

} // namespace dxmt

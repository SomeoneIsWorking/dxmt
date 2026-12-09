#include "d3d9_device.hpp"

namespace dxmt {

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateTexture(
    UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DTexture9 **ppTexture,
    HANDLE *pSharedHandle
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateTexture", 0, this, [&]() -> HRESULT {
    if (!ppTexture)
      return D3DERR_INVALIDCALL;
    *ppTexture = nullptr;
    if (pSharedHandle)
      return D3DERR_NOTAVAILABLE;
    IDirect3DBaseTexture9 *texture = nullptr;
    HRESULT hr = D3D9CreateTexture(this, Width, Height, Levels, 1, Usage, Format, Pool, &texture);
    if (FAILED(hr))
      return hr;
    *ppTexture = static_cast<IDirect3DTexture9 *>(texture);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateCubeTexture(
    UINT EdgeLength, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DCubeTexture9 **ppCubeTexture,
    HANDLE *pSharedHandle
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateCubeTexture", 0, this, [&]() -> HRESULT {
    if (!ppCubeTexture)
      return D3DERR_INVALIDCALL;
    *ppCubeTexture = nullptr;
    if (pSharedHandle)
      return D3DERR_NOTAVAILABLE;
    IDirect3DBaseTexture9 *texture = nullptr;
    HRESULT hr = D3D9CreateTexture(this, EdgeLength, EdgeLength, Levels, 6, Usage, Format, Pool, &texture);
    if (FAILED(hr))
      return hr;
    *ppCubeTexture = static_cast<IDirect3DCubeTexture9 *>(texture);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateVolumeTexture(
    UINT Width, UINT Height, UINT Depth, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool,
    IDirect3DVolumeTexture9 **ppVolumeTexture, HANDLE *pSharedHandle
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateVolumeTexture", 0, this, [&]() -> HRESULT {
    if (!ppVolumeTexture)
      return D3DERR_INVALIDCALL;
    *ppVolumeTexture = nullptr;
    if (pSharedHandle)
      return D3DERR_NOTAVAILABLE;
    return D3D9CreateVolumeTexture(this, Width, Height, Depth, Levels, Usage, Format, Pool, ppVolumeTexture);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateVertexBuffer(
    UINT Length, DWORD Usage, DWORD FVF, D3DPOOL Pool, IDirect3DVertexBuffer9 **ppVertexBuffer, HANDLE *pSharedHandle
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateVertexBuffer", 0, this, [&]() -> HRESULT {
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
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateIndexBuffer(
    UINT Length, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DIndexBuffer9 **ppIndexBuffer,
    HANDLE *pSharedHandle
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateIndexBuffer", 0, this, [&]() -> HRESULT {
    if (!ppIndexBuffer)
      return D3DERR_INVALIDCALL;
    *ppIndexBuffer = nullptr;
    if (!Length || pSharedHandle || (Format != D3DFMT_INDEX16 && Format != D3DFMT_INDEX32))
      return D3DERR_INVALIDCALL;
    D3DINDEXBUFFER_DESC desc = {};
    desc.Format = Format;
    desc.Type = D3DRTYPE_INDEXBUFFER;
    desc.Usage = Usage;
    desc.Pool = Pool;
    desc.Size = Length;
    *ppIndexBuffer = ref(new MTLD3D9IndexBuffer(this, desc));
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateRenderTarget(
    UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality,
    BOOL Lockable, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateRenderTarget", 0, this, [&]() -> HRESULT {
    return CreateRenderTargetEx(
        Width, Height, Format, MultiSample, MultisampleQuality, Lockable, ppSurface, pSharedHandle, 0
    );
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateRenderTargetEx(
    UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality,
    BOOL Lockable, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle, DWORD Usage
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateRenderTargetEx", 0, this, [&]() -> HRESULT {
    if (!ppSurface)
      return D3DERR_INVALIDCALL;
    *ppSurface = nullptr;
    if (MultiSample != D3DMULTISAMPLE_NONE || pSharedHandle)
      return D3DERR_NOTAVAILABLE;
    MTLD3D9Surface *surface = nullptr;
    HRESULT hr =
        D3D9CreateSurface(this, Width, Height, Format, Usage | D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, &surface);
    if (FAILED(hr))
      return hr;
    *ppSurface = surface;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateDepthStencilSurface(
    UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality,
    BOOL Discard, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateDepthStencilSurface", 0, this, [&]() -> HRESULT {
    return CreateDepthStencilSurfaceEx(
        Width, Height, Format, MultiSample, MultisampleQuality, Discard, ppSurface, pSharedHandle, 0
    );
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateDepthStencilSurfaceEx(
    UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality,
    BOOL Discard, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle, DWORD Usage
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateDepthStencilSurfaceEx", 0, this, [&]() -> HRESULT {
    if (!ppSurface)
      return D3DERR_INVALIDCALL;
    *ppSurface = nullptr;
    if (MultiSample != D3DMULTISAMPLE_NONE || pSharedHandle)
      return D3DERR_NOTAVAILABLE;
    MTLD3D9Surface *surface = nullptr;
    HRESULT hr =
        D3D9CreateSurface(this, Width, Height, Format, Usage | D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, &surface);
    if (FAILED(hr))
      return hr;
    if (!surface->image()->format().depth) {
      surface->Release();
      return D3DERR_INVALIDCALL;
    }
    *ppSurface = surface;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateOffscreenPlainSurface(
    UINT Width, UINT Height, D3DFORMAT Format, D3DPOOL Pool, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateOffscreenPlainSurface", 0, this, [&]() -> HRESULT {
    return CreateOffscreenPlainSurfaceEx(Width, Height, Format, Pool, ppSurface, pSharedHandle, 0);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateOffscreenPlainSurfaceEx(
    UINT Width, UINT Height, D3DFORMAT Format, D3DPOOL Pool, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle,
    DWORD Usage
) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateOffscreenPlainSurfaceEx", 0, this, [&]() -> HRESULT {
    if (!ppSurface)
      return D3DERR_INVALIDCALL;
    *ppSurface = nullptr;
    if (pSharedHandle || Pool == D3DPOOL_MANAGED)
      return D3DERR_INVALIDCALL;
    MTLD3D9Surface *surface = nullptr;
    HRESULT hr = D3D9CreateSurface(this, Width, Height, Format, Usage, Pool, &surface);
    if (FAILED(hr))
      return hr;
    *ppSurface = surface;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateVertexDeclaration(const D3DVERTEXELEMENT9 *pVertexElements, IDirect3DVertexDeclaration9 **ppDecl) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateVertexDeclaration", 0, this, [&]() -> HRESULT {
    if (!ppDecl || !pVertexElements)
      return D3DERR_INVALIDCALL;
    *ppDecl = nullptr;
    std::vector<D3DVERTEXELEMENT9> elements;
    for (auto e = pVertexElements; e->Stream != 0xff; e++) {
      if (e->Stream >= kD3D9StreamCount || !D3D9DeclTypeSize(e->Type))
        return D3DERR_INVALIDCALL;
      elements.push_back(*e);
    }
    *ppDecl = ref(new MTLD3D9VertexDeclaration(this, std::move(elements), 0));
    return D3D_OK;
  });
}

MTLD3D9VertexDeclaration *
MTLD3D9Device::declarationForFVF(DWORD fvf) {
  auto it = fvf_declarations_.find(fvf);
  if (it != fvf_declarations_.end())
    return it->second.ptr();
  std::vector<D3DVERTEXELEMENT9> elements;
  if (!D3D9ElementsFromFVF(fvf, elements))
    return nullptr;
  auto decl = new MTLD3D9VertexDeclaration(this, std::move(elements), fvf);
  fvf_declarations_[fvf] = decl;
  return decl;
}

} // namespace dxmt

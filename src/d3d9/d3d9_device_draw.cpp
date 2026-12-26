#include "d3d9_device.hpp"
#include <algorithm>

namespace dxmt {

namespace {

// Vertices a primitive count spans.
UINT
VertexCount(D3DPRIMITIVETYPE type, UINT primitives) {
  switch (type) {
  case D3DPT_POINTLIST:
    return primitives;
  case D3DPT_LINELIST:
    return primitives * 2;
  case D3DPT_LINESTRIP:
    return primitives + 1;
  case D3DPT_TRIANGLELIST:
    return primitives * 3;
  case D3DPT_TRIANGLESTRIP:
  case D3DPT_TRIANGLEFAN:
    return primitives + 2;
  default:
    return 0;
  }
}

} // namespace

void
MTLD3D9Device::targetsWritten(bool color, bool depth) {
  if (color && render_target_)
    render_target_->image()->gpuWrote(render_target_->subresource());
  if (depth && depth_stencil_)
    depth_stencil_->image()->gpuWrote(depth_stencil_->subresource());
}

HRESULT
MTLD3D9Device::draw(const D3D9DrawCall &call) {
  if (!call.primitive_count)
    return D3D_OK;
  HRESULT hr = renderer_->draw(state_, drawTargets(), call);
  call_log_.draw(state_, drawTargets(), call, hr);
  if (FAILED(hr))
    return hr;
  auto &rs = state_.render_states;
  targetsWritten(rs[D3DRS_COLORWRITEENABLE] != 0, rs[D3DRS_ZWRITEENABLE] || rs[D3DRS_STENCILENABLE]);
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::BeginScene() {
  return D3D9Method(&calls_, "IDirect3DDevice9", "BeginScene", 0, this, [&]() -> HRESULT {
    if (in_scene_)
      return D3DERR_INVALIDCALL;
    in_scene_ = true;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::EndScene() {
  return D3D9Method(&calls_, "IDirect3DDevice9", "EndScene", 0, this, [&]() -> HRESULT {
    if (!in_scene_)
      return D3DERR_INVALIDCALL;
    in_scene_ = false;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::Clear(DWORD Count, const D3DRECT *pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "Clear", 0, this, [&]() -> HRESULT {
    if (Count && !pRects)
      return D3DERR_INVALIDCALL;
    if ((Flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && !depth_stencil_)
      return D3DERR_INVALIDCALL;
    if ((Flags & D3DCLEAR_STENCIL) && !depth_stencil_->image()->format().stencil)
      return D3DERR_INVALIDCALL;
    if (!(Flags & (D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)))
      return D3D_OK;

    // A clear covers the viewport, and the scissor rectangle when the scissor test is on.
    auto &vp = state_.viewport;
    RECT area = {LONG(vp.X), LONG(vp.Y), LONG(vp.X + vp.Width), LONG(vp.Y + vp.Height)};
    if (state_.render_states[D3DRS_SCISSORTESTENABLE]) {
      area.left = std::max(area.left, state_.scissor.left);
      area.top = std::max(area.top, state_.scissor.top);
      area.right = std::min(area.right, state_.scissor.right);
      area.bottom = std::min(area.bottom, state_.scissor.bottom);
    }
    area.right = std::min(area.right, LONG(render_target_->width()));
    area.bottom = std::min(area.bottom, LONG(render_target_->height()));

    std::vector<RECT> rects;
    auto add = [&](RECT r) {
      r.left = std::max(r.left, area.left);
      r.top = std::max(r.top, area.top);
      r.right = std::min(r.right, area.right);
      r.bottom = std::min(r.bottom, area.bottom);
      if (r.left < r.right && r.top < r.bottom)
        rects.push_back(r);
    };
    if (Count) {
      for (DWORD i = 0; i < Count; i++)
        add({pRects[i].x1, pRects[i].y1, pRects[i].x2, pRects[i].y2});
    } else {
      add(area);
    }
    renderer_->fillRects(&state_, drawTargets(), rects, Flags, Color, Z, Stencil);
    call_log_.clear(drawTargets(), rects, Flags, Color);
    targetsWritten(Flags & D3DCLEAR_TARGET, Flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL));
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawPrimitive(D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT PrimitiveCount) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "DrawPrimitive", 0, this, [&]() -> HRESULT {
    D3D9DrawCall call = {};
    call.type = PrimitiveType;
    call.primitive_count = PrimitiveCount;
    call.start_vertex = StartVertex;
    return draw(call);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawIndexedPrimitive(
    D3DPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT MinVertexIndex, UINT NumVertices, UINT startIndex,
    UINT primCount
) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "DrawIndexedPrimitive", 0, this, [&]() -> HRESULT {
    D3D9DrawCall call = {};
    call.type = PrimitiveType;
    call.primitive_count = primCount;
    call.indexed = true;
    call.base_vertex = BaseVertexIndex;
    call.start_index = startIndex;
    return draw(call);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawPrimitiveUP(
    D3DPRIMITIVETYPE PrimitiveType, UINT PrimitiveCount, const void *pVertexStreamZeroData, UINT VertexStreamZeroStride
) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "DrawPrimitiveUP", 0, this, [&]() -> HRESULT {
    if (!pVertexStreamZeroData || !VertexStreamZeroStride)
      return D3DERR_INVALIDCALL;
    D3D9DrawCall call = {};
    call.type = PrimitiveType;
    call.primitive_count = PrimitiveCount;
    call.up_vertices = pVertexStreamZeroData;
    call.up_stride = VertexStreamZeroStride;
    call.up_vertex_count = VertexCount(PrimitiveType, PrimitiveCount);
    HRESULT hr = draw(call);
    // The UP draws leave stream 0 unset, as D3D9 does.
    state_.streams[0].buffer = nullptr;
    state_.streams[0].offset = 0;
    state_.streams[0].stride = 0;
    return hr;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawIndexedPrimitiveUP(
    D3DPRIMITIVETYPE PrimitiveType, UINT MinVertexIndex, UINT NumVertices, UINT PrimitiveCount, const void *pIndexData,
    D3DFORMAT IndexDataFormat, const void *pVertexStreamZeroData, UINT VertexStreamZeroStride
) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "DrawIndexedPrimitiveUP", 0, this, [&]() -> HRESULT {
    if (!pVertexStreamZeroData || !VertexStreamZeroStride || !pIndexData ||
        (IndexDataFormat != D3DFMT_INDEX16 && IndexDataFormat != D3DFMT_INDEX32))
      return D3DERR_INVALIDCALL;
    D3D9DrawCall call = {};
    call.type = PrimitiveType;
    call.primitive_count = PrimitiveCount;
    call.indexed = true;
    call.up_vertices = pVertexStreamZeroData;
    call.up_stride = VertexStreamZeroStride;
    call.up_vertex_count = MinVertexIndex + NumVertices;
    call.up_indices = pIndexData;
    call.up_index_format = IndexDataFormat;
    HRESULT hr = draw(call);
    state_.streams[0].buffer = nullptr;
    state_.streams[0].offset = 0;
    state_.streams[0].stride = 0;
    state_.indices = nullptr;
    return hr;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::ProcessVertices(
    UINT SrcStartIndex, UINT DestIndex, UINT VertexCount, IDirect3DVertexBuffer9 *pDestBuffer,
    IDirect3DVertexDeclaration9 *pVertexDecl, DWORD Flags
) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "ProcessVertices", 0, this, [&]() -> HRESULT {
    D3D9_STUB_LOG("IDirect3DDevice9::ProcessVertices");
    return D3DERR_INVALIDCALL;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawRectPatch(UINT Handle, const float *pNumSegs, const D3DRECTPATCH_INFO *pRectPatchInfo) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "DrawRectPatch", 0, this, [&]() -> HRESULT {
    D3D9_STUB_LOG("IDirect3DDevice9::DrawRectPatch");
    return D3DERR_INVALIDCALL;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DrawTriPatch(UINT Handle, const float *pNumSegs, const D3DTRIPATCH_INFO *pTriPatchInfo) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "DrawTriPatch", 0, this, [&]() -> HRESULT {
    D3D9_STUB_LOG("IDirect3DDevice9::DrawTriPatch");
    return D3DERR_INVALIDCALL;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::DeletePatch(UINT Handle) {
  return D3D9Method(&calls_, "IDirect3DDevice9", "DeletePatch", 0, this, [&]() -> HRESULT {
    D3D9_STUB_LOG("IDirect3DDevice9::DeletePatch");
    return D3DERR_INVALIDCALL;
  });
}

} // namespace dxmt

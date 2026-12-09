#include "d3d9_vertex_declaration.hpp"
#include "com/com_pointer.hpp"
#include "d3d9_device.hpp"
#include <algorithm>

namespace dxmt {

MTLD3D9VertexDeclaration::MTLD3D9VertexDeclaration(
    MTLD3D9Device *device, std::vector<D3DVERTEXELEMENT9> elements, DWORD fvf
) :
    MTLD3D9DeviceChild(device),
    elements_(std::move(elements)),
    fvf_(fvf) {}

HRESULT STDMETHODCALLTYPE
MTLD3D9VertexDeclaration::QueryInterface(REFIID riid, void **ppvObject) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVertexDeclaration9", "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DVertexDeclaration9)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9VertexDeclaration::GetDeclaration(D3DVERTEXELEMENT9 *pElement, UINT *pNumElements) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DVertexDeclaration9", "GetDeclaration", 0, this, [&]() -> HRESULT {
    if (!pNumElements)
      return D3DERR_INVALIDCALL;
    *pNumElements = UINT(elements_.size() + 1);
    if (pElement) {
      std::copy(elements_.begin(), elements_.end(), pElement);
      pElement[elements_.size()] = D3DDECL_END();
    }
    return D3D_OK;
  });
}

uint32_t
D3D9DeclTypeSize(BYTE type) {
  switch (type) {
  case D3DDECLTYPE_FLOAT1:
    return 4;
  case D3DDECLTYPE_FLOAT2:
    return 8;
  case D3DDECLTYPE_FLOAT3:
    return 12;
  case D3DDECLTYPE_FLOAT4:
    return 16;
  case D3DDECLTYPE_D3DCOLOR:
  case D3DDECLTYPE_UBYTE4:
  case D3DDECLTYPE_UBYTE4N:
  case D3DDECLTYPE_SHORT2:
  case D3DDECLTYPE_SHORT2N:
  case D3DDECLTYPE_USHORT2N:
  case D3DDECLTYPE_UDEC3:
  case D3DDECLTYPE_DEC3N:
  case D3DDECLTYPE_FLOAT16_2:
    return 4;
  case D3DDECLTYPE_SHORT4:
  case D3DDECLTYPE_SHORT4N:
  case D3DDECLTYPE_USHORT4N:
  case D3DDECLTYPE_FLOAT16_4:
    return 8;
  default:
    return 0;
  }
}

uint32_t
D3D9FVFStride(DWORD fvf) {
  std::vector<D3DVERTEXELEMENT9> elements;
  if (!D3D9ElementsFromFVF(fvf, elements))
    return 0;
  uint32_t stride = 0;
  for (auto &e : elements)
    stride = std::max(stride, uint32_t(e.Offset) + D3D9DeclTypeSize(e.Type));
  return stride;
}

bool
D3D9ElementsFromFVF(DWORD fvf, std::vector<D3DVERTEXELEMENT9> &out) {
  out.clear();
  WORD offset = 0;
  auto add = [&](BYTE type, BYTE usage, BYTE usage_index) {
    out.push_back({0, offset, type, D3DDECLMETHOD_DEFAULT, usage, usage_index});
    offset += WORD(D3D9DeclTypeSize(type));
  };

  switch (fvf & D3DFVF_POSITION_MASK) {
  case 0:
    break;
  case D3DFVF_XYZ:
    add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0);
    break;
  case D3DFVF_XYZRHW:
    add(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_POSITIONT, 0);
    break;
  case D3DFVF_XYZW:
    add(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_POSITION, 0);
    break;
  case D3DFVF_XYZB1:
  case D3DFVF_XYZB2:
  case D3DFVF_XYZB3:
  case D3DFVF_XYZB4:
  case D3DFVF_XYZB5: {
    add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0);
    unsigned betas = ((fvf & D3DFVF_POSITION_MASK) - D3DFVF_XYZB1) / 2 + 1;
    bool indices = fvf & (D3DFVF_LASTBETA_UBYTE4 | D3DFVF_LASTBETA_D3DCOLOR);
    unsigned weights = indices ? betas - 1 : betas;
    if (weights)
      add(BYTE(D3DDECLTYPE_FLOAT1 + weights - 1), D3DDECLUSAGE_BLENDWEIGHT, 0);
    if (indices)
      add(fvf & D3DFVF_LASTBETA_UBYTE4 ? D3DDECLTYPE_UBYTE4 : D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_BLENDINDICES, 0);
    break;
  }
  default:
    return false;
  }

  if (fvf & D3DFVF_NORMAL)
    add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_NORMAL, 0);
  if (fvf & D3DFVF_PSIZE)
    add(D3DDECLTYPE_FLOAT1, D3DDECLUSAGE_PSIZE, 0);
  if (fvf & D3DFVF_DIFFUSE)
    add(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 0);
  if (fvf & D3DFVF_SPECULAR)
    add(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 1);

  unsigned tex_count = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
  if (tex_count > 8)
    return false;
  for (unsigned i = 0; i < tex_count; i++) {
    static constexpr BYTE kTypes[] = {D3DDECLTYPE_FLOAT2, D3DDECLTYPE_FLOAT3, D3DDECLTYPE_FLOAT4, D3DDECLTYPE_FLOAT1};
    add(kTypes[(fvf >> (16 + i * 2)) & 3], D3DDECLUSAGE_TEXCOORD, BYTE(i));
  }
  return true;
}

} // namespace dxmt

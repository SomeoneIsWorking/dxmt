#pragma once

#include "d3d9_device_child.hpp"
#include <vector>

namespace dxmt {

// A vertex layout: from CreateVertexDeclaration, or made for an FVF code.
class MTLD3D9VertexDeclaration final : public MTLD3D9DeviceChild<IDirect3DVertexDeclaration9> {
public:
  // `elements` without the D3DDECL_END terminator
  MTLD3D9VertexDeclaration(MTLD3D9Device *device, std::vector<D3DVERTEXELEMENT9> elements, DWORD fvf);

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;
  HRESULT STDMETHODCALLTYPE
  GetDevice(IDirect3DDevice9 **ppDevice) override {
    return MTLD3D9DeviceChild::GetDevice(ppDevice);
  }
  HRESULT STDMETHODCALLTYPE GetDeclaration(D3DVERTEXELEMENT9 *pElement, UINT *pNumElements) override;

  const std::vector<D3DVERTEXELEMENT9> &
  elements() const {
    return elements_;
  }

  // the FVF code it was made for, or 0
  DWORD
  fvf() const {
    return fvf_;
  }

private:
  std::vector<D3DVERTEXELEMENT9> elements_;
  DWORD fvf_;
};

// The elements an FVF code describes, all in stream 0; false for a code that isn't valid.
bool D3D9ElementsFromFVF(DWORD fvf, std::vector<D3DVERTEXELEMENT9> &out);

// The size in bytes of one vertex of an FVF code, or 0 for a code that isn't valid.
uint32_t D3D9FVFStride(DWORD fvf);

// The size in bytes of one element of a D3DDECLTYPE, or 0 for an unknown type.
uint32_t D3D9DeclTypeSize(BYTE type);

} // namespace dxmt

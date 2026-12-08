#pragma once

#include "d3d9_device_child.hpp"
#include "d3d9_shader_bytecode.hpp"
#include <cstring>
#include <vector>

namespace dxmt {

// A vertex or pixel shader: its tokens, as decoded, and an id its Metal functions are cached by.
template <typename Base> class MTLD3D9Shader final : public MTLD3D9DeviceChild<Base> {
public:
  // `id` is unique among the device's shaders
  MTLD3D9Shader(MTLD3D9Device *device, uint64_t id, const DWORD *tokens, size_t size, D3D9ShaderProgram program)
      : MTLD3D9DeviceChild<Base>(device), tokens_(tokens, tokens + size / sizeof(DWORD)),
        program_(std::move(program)), id_(id) {}

  HRESULT STDMETHODCALLTYPE
  QueryInterface(REFIID riid, void **ppvObject) override {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(Base)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE
  GetDevice(IDirect3DDevice9 **ppDevice) override {
    return MTLD3D9DeviceChild<Base>::GetDevice(ppDevice);
  }

  HRESULT STDMETHODCALLTYPE
  GetFunction(void *pData, UINT *pSizeOfData) override {
    if (!pSizeOfData)
      return D3DERR_INVALIDCALL;
    UINT size = UINT(tokens_.size() * sizeof(DWORD));
    if (!pData) {
      *pSizeOfData = size;
      return D3D_OK;
    }
    if (*pSizeOfData < size)
      return D3DERR_INVALIDCALL;
    std::memcpy(pData, tokens_.data(), size);
    *pSizeOfData = size;
    return D3D_OK;
  }

  const D3D9ShaderProgram &
  program() const {
    return program_;
  }

  uint64_t
  id() const {
    return id_;
  }

private:
  std::vector<DWORD> tokens_;
  D3D9ShaderProgram program_;
  uint64_t id_;
};

using MTLD3D9VertexShader = MTLD3D9Shader<IDirect3DVertexShader9>;
using MTLD3D9PixelShader = MTLD3D9Shader<IDirect3DPixelShader9>;

} // namespace dxmt

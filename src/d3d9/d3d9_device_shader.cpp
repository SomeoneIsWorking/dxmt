#include "d3d9_device.hpp"
#include "d3d9_shader.hpp"
#include <cstring>

namespace dxmt {

namespace {

template <typename Shader>
HRESULT
CreateShader(MTLD3D9Device *device, uint64_t id, const DWORD *function, bool pixel, Shader **out) {
  // D3D8 has vs_1_1 and ps_1_4 at most
  uint32_t max_version = !device->d3d8() ? 0x300 : pixel ? 0x104 : 0x101;
  if (!out)
    return D3DERR_INVALIDCALL;
  *out = nullptr;
  if (!function)
    return D3DERR_INVALIDCALL;
  D3D9ShaderProgram program;
  size_t size = 0;
  if (!D3D9DecodeShader(function, program, size) || program.pixel != pixel || program.version() > max_version)
    return D3DERR_INVALIDCALL;
  *out = ref(new Shader(device, id, function, size, std::move(program)));
  return D3D_OK;
}

template <typename T>
HRESULT
GetConstants(const T *src, size_t registers, size_t width, UINT start, T *data, UINT count) {
  if (!data || start > registers || count > registers - start)
    return D3DERR_INVALIDCALL;
  std::memcpy(data, src + start * width, sizeof(T) * width * count);
  return D3D_OK;
}

} // namespace

template <typename T, size_t Registers>
HRESULT
MTLD3D9Device::setConstants(T *dst, size_t width, std::bitset<Registers> *mask, UINT start, const T *data, UINT count) {
  if (!data || start > Registers || count > Registers - start)
    return D3DERR_INVALIDCALL;
  std::memcpy(dst + start * width, data, sizeof(T) * width * count);
  if (mask) {
    for (UINT i = 0; i < count; i++)
      mask->set(start + i);
  }
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreateVertexShader(const DWORD *pFunction, IDirect3DVertexShader9 **ppShader) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreateVertexShader", 0, this, [&]() -> HRESULT {
    MTLD3D9VertexShader *shader = nullptr;
    HRESULT hr = CreateShader(this, next_shader_id_++, pFunction, false, &shader);
    if (ppShader)
      *ppShader = shader;
    return hr;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexShader(IDirect3DVertexShader9 *pShader) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetVertexShader", 0, this, [&]() -> HRESULT {
    writeState().vertex_shader = static_cast<MTLD3D9VertexShader *>(pShader);
    if (auto mask = recordMask())
      mask->vertex_shader = true;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexShader(IDirect3DVertexShader9 **ppShader) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetVertexShader", 0, this, [&]() -> HRESULT {
    if (!ppShader)
      return D3DERR_INVALIDCALL;
    *ppShader = state_.vertex_shader.ptr() ? ref(state_.vertex_shader.ptr()) : nullptr;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexShaderConstantF(UINT StartRegister, const float *pConstantData, UINT Vector4fCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetVertexShaderConstantF", 0, this, [&]() -> HRESULT {
    auto mask = recordMask();
    return setConstants(&writeState().vs_constants.f[0][0], 4, mask ? &mask->vs_constants.f : nullptr, StartRegister,
                        pConstantData, Vector4fCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexShaderConstantF(UINT StartRegister, float *pConstantData, UINT Vector4fCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetVertexShaderConstantF", 0, this, [&]() -> HRESULT {
    return GetConstants(&state_.vs_constants.f[0][0], kD3D9VSFloatConstants, 4, StartRegister, pConstantData, Vector4fCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexShaderConstantI(UINT StartRegister, const int *pConstantData, UINT Vector4iCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetVertexShaderConstantI", 0, this, [&]() -> HRESULT {
    auto mask = recordMask();
    return setConstants(&writeState().vs_constants.i[0][0], 4, mask ? &mask->vs_constants.i : nullptr, StartRegister,
                        reinterpret_cast<const int32_t *>(pConstantData), Vector4iCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexShaderConstantI(UINT StartRegister, int *pConstantData, UINT Vector4iCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetVertexShaderConstantI", 0, this, [&]() -> HRESULT {
    return GetConstants(&state_.vs_constants.i[0][0], kD3D9ShaderIntConstants, 4, StartRegister,
                        reinterpret_cast<int32_t *>(pConstantData), Vector4iCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetVertexShaderConstantB(UINT StartRegister, const BOOL *pConstantData, UINT BoolCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetVertexShaderConstantB", 0, this, [&]() -> HRESULT {
    auto mask = recordMask();
    return setConstants(writeState().vs_constants.b, 1, mask ? &mask->vs_constants.b : nullptr, StartRegister, pConstantData, BoolCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetVertexShaderConstantB(UINT StartRegister, BOOL *pConstantData, UINT BoolCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetVertexShaderConstantB", 0, this, [&]() -> HRESULT {
    return GetConstants(state_.vs_constants.b, kD3D9ShaderBoolConstants, 1, StartRegister, pConstantData, BoolCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::CreatePixelShader(const DWORD *pFunction, IDirect3DPixelShader9 **ppShader) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "CreatePixelShader", 0, this, [&]() -> HRESULT {
    MTLD3D9PixelShader *shader = nullptr;
    HRESULT hr = CreateShader(this, next_shader_id_++, pFunction, true, &shader);
    if (ppShader)
      *ppShader = shader;
    return hr;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPixelShader(IDirect3DPixelShader9 *pShader) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetPixelShader", 0, this, [&]() -> HRESULT {
    writeState().pixel_shader = static_cast<MTLD3D9PixelShader *>(pShader);
    if (auto mask = recordMask())
      mask->pixel_shader = true;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPixelShader(IDirect3DPixelShader9 **ppShader) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetPixelShader", 0, this, [&]() -> HRESULT {
    if (!ppShader)
      return D3DERR_INVALIDCALL;
    *ppShader = state_.pixel_shader.ptr() ? ref(state_.pixel_shader.ptr()) : nullptr;
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPixelShaderConstantF(UINT StartRegister, const float *pConstantData, UINT Vector4fCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetPixelShaderConstantF", 0, this, [&]() -> HRESULT {
    auto mask = recordMask();
    return setConstants(&writeState().ps_constants.f[0][0], 4, mask ? &mask->ps_constants.f : nullptr, StartRegister,
                        pConstantData, Vector4fCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPixelShaderConstantF(UINT StartRegister, float *pConstantData, UINT Vector4fCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetPixelShaderConstantF", 0, this, [&]() -> HRESULT {
    return GetConstants(&state_.ps_constants.f[0][0], kD3D9PSFloatConstants, 4, StartRegister, pConstantData, Vector4fCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPixelShaderConstantI(UINT StartRegister, const int *pConstantData, UINT Vector4iCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetPixelShaderConstantI", 0, this, [&]() -> HRESULT {
    auto mask = recordMask();
    return setConstants(&writeState().ps_constants.i[0][0], 4, mask ? &mask->ps_constants.i : nullptr, StartRegister,
                        reinterpret_cast<const int32_t *>(pConstantData), Vector4iCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPixelShaderConstantI(UINT StartRegister, int *pConstantData, UINT Vector4iCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetPixelShaderConstantI", 0, this, [&]() -> HRESULT {
    return GetConstants(&state_.ps_constants.i[0][0], kD3D9ShaderIntConstants, 4, StartRegister,
                        reinterpret_cast<int32_t *>(pConstantData), Vector4iCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::SetPixelShaderConstantB(UINT StartRegister, const BOOL *pConstantData, UINT BoolCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "SetPixelShaderConstantB", 0, this, [&]() -> HRESULT {
    auto mask = recordMask();
    return setConstants(writeState().ps_constants.b, 1, mask ? &mask->ps_constants.b : nullptr, StartRegister, pConstantData, BoolCount);
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Device::GetPixelShaderConstantB(UINT StartRegister, BOOL *pConstantData, UINT BoolCount) {
  return D3D9Logged(&trace_, "IDirect3DDevice9", "GetPixelShaderConstantB", 0, this, [&]() -> HRESULT {
    return GetConstants(state_.ps_constants.b, kD3D9ShaderBoolConstants, 1, StartRegister, pConstantData, BoolCount);
  });
}

} // namespace dxmt

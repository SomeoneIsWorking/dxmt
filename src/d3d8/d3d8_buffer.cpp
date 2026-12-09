/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_buffer.cpp, at commit
 * 4e89ac3885be2362e8a4b5721487e63050b15d38.
 *
 * Copyright (c) 2017 Philip Rebohle
 * Copyright (c) 2019 Joshua Ashton
 * Copyright (c) 2019 Robin Kertels
 * Copyright (c) 2023 Jeffrey Ellison
 *
 * Licensed under the zlib/libpng license, see src/util/dxvk.LICENSE.
 *
 * Altered for DXMT: the dxmt namespace and DXMT's util headers.
 */

#include "d3d8_buffer.hpp"
#include "d3d8_device.hpp"

namespace dxmt {

  // D3D8VertexBuffer

  D3D8VertexBuffer::D3D8VertexBuffer(
          D3D8Device*                         pDevice,
          Com<d3d9::IDirect3DVertexBuffer9>&& pBuffer,
          D3DPOOL                             Pool,
          DWORD                               Usage)
    : D3D8VertexBufferBase(pDevice, std::move(pBuffer), Pool, Usage) {
  }

  D3DRESOURCETYPE STDMETHODCALLTYPE D3D8VertexBuffer::GetType() { return D3DRTYPE_VERTEXBUFFER; }

  HRESULT STDMETHODCALLTYPE D3D8VertexBuffer::GetDesc(D3DVERTEXBUFFER_DESC* pDesc) {
    return GetD3D9()->GetDesc(reinterpret_cast<d3d9::D3DVERTEXBUFFER_DESC*>(pDesc));
  }

  // D3D8IndexBuffer

  D3D8IndexBuffer::D3D8IndexBuffer(
          D3D8Device*                        pDevice,
          Com<d3d9::IDirect3DIndexBuffer9>&& pBuffer,
          D3DPOOL                            Pool,
          DWORD                              Usage)
    : D3D8IndexBufferBase(pDevice, std::move(pBuffer), Pool, Usage) {
  }

  D3DRESOURCETYPE STDMETHODCALLTYPE D3D8IndexBuffer::GetType() { return D3DRTYPE_INDEXBUFFER; }

  HRESULT STDMETHODCALLTYPE D3D8IndexBuffer::GetDesc(D3DINDEXBUFFER_DESC* pDesc) {
    return GetD3D9()->GetDesc(reinterpret_cast<d3d9::D3DINDEXBUFFER_DESC*>(pDesc));
  }

}

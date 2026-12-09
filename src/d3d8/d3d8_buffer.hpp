/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_buffer.h, at commit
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

#pragma once

#include "d3d8_include.hpp"
#include "d3d8_options.hpp"
#include "d3d8_resource.hpp"

namespace dxmt {

  template <typename D3D9, typename D3D8>
  class D3D8Buffer : public D3D8Resource<D3D9, D3D8> {

  public:

    D3D8Buffer(
            D3D8Device*     pDevice,
            Com<D3D9>&&     pBuffer,
            D3DPOOL         Pool,
            DWORD           Usage)
      : D3D8Resource<D3D9, D3D8> (pDevice, Pool, std::move(pBuffer))
      , m_usage                  (Usage) {
      m_options = this->GetParent()->GetOptions();
    }

    HRESULT STDMETHODCALLTYPE Lock(
            UINT   OffsetToLock,
            UINT   SizeToLock,
            BYTE** ppbData,
            DWORD  Flags) final {

      if (unlikely(m_options->forceLegacyBuffers &&
                !((m_usage & D3DUSAGE_DYNAMIC) && (m_usage & D3DUSAGE_WRITEONLY))))
        Flags &= ~D3DLOCK_DISCARD;

      return this->GetD3D9()->Lock(
        OffsetToLock,
        SizeToLock,
        reinterpret_cast<void**>(ppbData),
        Flags);
    }

    HRESULT STDMETHODCALLTYPE Unlock() final {
      return this->GetD3D9()->Unlock();
    }

    void STDMETHODCALLTYPE PreLoad() final {
      this->GetD3D9()->PreLoad();
    }

  protected:

    const D3D8Options* m_options = nullptr;
    const DWORD        m_usage   = 0;

  };


  using D3D8VertexBufferBase = D3D8Buffer<d3d9::IDirect3DVertexBuffer9, IDirect3DVertexBuffer8>;
  class D3D8VertexBuffer : public D3D8VertexBufferBase {

  public:

    D3D8VertexBuffer(
            D3D8Device*                         pDevice,
            Com<d3d9::IDirect3DVertexBuffer9>&& pBuffer,
            D3DPOOL                             Pool,
            DWORD                               Usage);

    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() final;

    HRESULT STDMETHODCALLTYPE GetDesc(D3DVERTEXBUFFER_DESC* pDesc) final;

  };

  using D3D8IndexBufferBase = D3D8Buffer<d3d9::IDirect3DIndexBuffer9, IDirect3DIndexBuffer8>;
  class D3D8IndexBuffer final : public D3D8IndexBufferBase {

  public:

    D3D8IndexBuffer(
            D3D8Device*                        pDevice,
            Com<d3d9::IDirect3DIndexBuffer9>&& pBuffer,
            D3DPOOL                            Pool,
            DWORD                              Usage);

    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() final;

    HRESULT STDMETHODCALLTYPE GetDesc(D3DINDEXBUFFER_DESC* pDesc) final;

  };

}

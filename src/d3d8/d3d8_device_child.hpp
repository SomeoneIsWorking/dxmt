/*
 * Adapted from DXVK (https://github.com/doitsujin/dxvk), src/d3d8/d3d8_device_child.h, at commit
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
#include "d3d8_wrapped_object.hpp"

namespace dxmt {

  class D3D8Device;

  template <typename D3D9, typename D3D8>
  class D3D8DeviceChild : public D3D8WrappedObject<D3D9, D3D8> {

  public:

    D3D8DeviceChild(D3D8Device* pDevice, Com<D3D9>&& Object)
      : D3D8WrappedObject<D3D9, D3D8>(std::move(Object))
      , m_parent( pDevice ) { }

    ULONG STDMETHODCALLTYPE AddRef() {
      uint32_t refCount = this->m_refCount++;

      if (unlikely(!refCount)) {
        this->AddRefPrivate();
        GetDevice()->AddRef();
      }

      return refCount + 1;
    }

    ULONG STDMETHODCALLTYPE Release() {
      uint32_t oldRefCount, refCount;

      do {
        oldRefCount = this->m_refCount.load();
        // clamp value to 0 to prevent underruns
        if (unlikely(!oldRefCount))
          return 0;
        refCount = oldRefCount - 1;
      } while (!this->m_refCount.compare_exchange_weak(oldRefCount, refCount));

      if (unlikely(!refCount)) {
        auto* pDevice = GetDevice();
        this->ReleasePrivate();
        pDevice->Release();
      }

      return refCount;
    }

    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice8** ppDevice) {
      InitReturnPtr(ppDevice);

      if (ppDevice == nullptr)
        return D3DERR_INVALIDCALL;

      *ppDevice = ref(GetDevice());

      return D3D_OK;
    }

    IDirect3DDevice8* GetDevice() {
      return reinterpret_cast<IDirect3DDevice8*>(m_parent);
    }

    D3D8Device* GetParent() {
      return m_parent;
    }

  protected:

    D3D8Device* m_parent = nullptr;

  };

}

#pragma once

#include "com/com_object.hpp"
#include "com/com_private_data.hpp"
#include "d3d9.h"
#include "d3d9_calls.hpp"
#include "log/log.hpp"

namespace dxmt {

class MTLD3D9Device;

// Logs the first call of an unimplemented method or case, named by `what`.
#define D3D9_STUB_LOG(what)                                                                                            \
  do {                                                                                                                 \
    static bool logged_ = false;                                                                                       \
    if (!logged_) {                                                                                                    \
      logged_ = true;                                                                                                  \
      WARN("d3d9: stub ", what);                                                                                       \
    }                                                                                                                  \
  } while (0)

IDirect3DDevice9Ex *D3D9DeviceAsInterface(MTLD3D9Device *device);
D3D9Calls &D3D9DeviceCalls(MTLD3D9Device *device);

/*
 * An object created by the device. Its public references keep the device
 * alive (D3D9 objects hold a reference on their device), and the device keeps
 * private references to objects it has bound so that they outlive their last
 * public Release.
 */
template <typename Base> class MTLD3D9DeviceChild : public ComObject<Base> {
public:
  MTLD3D9DeviceChild(MTLD3D9Device *device) : device_(device) {}

  ULONG STDMETHODCALLTYPE
  AddRef() override {
    uint32_t count = this->m_refCount++;
    if (unlikely(!count)) {
      this->AddRefPrivate();
      D3D9DeviceAsInterface(device_)->AddRef();
    }
    return count + 1;
  }

  ULONG STDMETHODCALLTYPE
  Release() override {
    uint32_t count = --this->m_refCount;
    if (unlikely(!count)) {
      auto device = D3D9DeviceAsInterface(device_);
      {
        auto lock = D3D9DeviceCalls(device_).lock();
        this->ReleasePrivate();
      }
      device->Release();
    }
    return count;
  }

  HRESULT STDMETHODCALLTYPE
  GetDevice(IDirect3DDevice9 **ppDevice) {
    if (!ppDevice)
      return D3DERR_INVALIDCALL;
    auto device = D3D9DeviceAsInterface(device_);
    device->AddRef();
    *ppDevice = device;
    return D3D_OK;
  }

  MTLD3D9Device *
  device() const {
    return device_;
  }

protected:
  MTLD3D9Device *device_;
};

/*
 * Private data (SetPrivateData and friends) on top of a device child: resources and volumes.
 */
template <typename Base> class MTLD3D9PrivateDataChild : public MTLD3D9DeviceChild<Base> {
public:
  using MTLD3D9DeviceChild<Base>::MTLD3D9DeviceChild;

  HRESULT STDMETHODCALLTYPE
  SetPrivateData(REFGUID refguid, const void *pData, DWORD SizeOfData, DWORD Flags) override {
    auto lock = D3D9DeviceCalls(this->device_).lock();
    HRESULT hr;
    if (Flags & D3DSPD_IUNKNOWN) {
      if (SizeOfData != sizeof(IUnknown *))
        return D3DERR_INVALIDCALL;
      hr = private_data_.setInterface(refguid, *reinterpret_cast<IUnknown *const *>(pData));
    } else {
      hr = private_data_.setData(refguid, SizeOfData, pData);
    }
    return FAILED(hr) ? D3DERR_INVALIDCALL : D3D_OK;
  }

  HRESULT STDMETHODCALLTYPE
  GetPrivateData(REFGUID refguid, void *pData, DWORD *pSizeOfData) override {
    if (!pSizeOfData)
      return D3DERR_INVALIDCALL;
    auto lock = D3D9DeviceCalls(this->device_).lock();
    UINT size = *pSizeOfData;
    HRESULT hr = private_data_.getData(refguid, &size, pData);
    *pSizeOfData = size;
    if (FAILED(hr))
      return pData ? D3DERR_MOREDATA : D3DERR_NOTFOUND;
    return D3D_OK;
  }

  HRESULT STDMETHODCALLTYPE
  FreePrivateData(REFGUID refguid) override {
    auto lock = D3D9DeviceCalls(this->device_).lock();
    HRESULT hr = private_data_.setData(refguid, 0, nullptr);
    return FAILED(hr) ? D3DERR_NOTFOUND : D3D_OK;
  }

  HRESULT STDMETHODCALLTYPE
  GetDevice(IDirect3DDevice9 **ppDevice) override {
    return MTLD3D9DeviceChild<Base>::GetDevice(ppDevice);
  }

protected:
  ComPrivateData private_data_;
};

/*
 * IDirect3DResource9 on top of a device child.
 */
template <typename Base> class MTLD3D9Resource : public MTLD3D9PrivateDataChild<Base> {
public:
  MTLD3D9Resource(MTLD3D9Device *device, D3DPOOL pool) : MTLD3D9PrivateDataChild<Base>(device), pool_(pool) {}

  DWORD STDMETHODCALLTYPE
  SetPriority(DWORD PriorityNew) override {
    DWORD old = priority_;
    priority_ = PriorityNew;
    return old;
  }

  DWORD STDMETHODCALLTYPE
  GetPriority() override {
    return priority_;
  }

  void STDMETHODCALLTYPE
  PreLoad() override {}

  D3DPOOL
  pool() const {
    return pool_;
  }

protected:
  D3DPOOL pool_;
  DWORD priority_ = 0;
};

} // namespace dxmt

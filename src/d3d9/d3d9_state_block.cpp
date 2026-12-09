#include "d3d9_state_block.hpp"
#include "d3d9_device.hpp"

namespace dxmt {

MTLD3D9StateBlock::MTLD3D9StateBlock(MTLD3D9Device *device, const D3D9StateMask &mask) :
    MTLD3D9DeviceChild(device),
    mask_(mask) {
  state_.reset(false, {}, device->d3d8());
}

HRESULT STDMETHODCALLTYPE
MTLD3D9StateBlock::QueryInterface(REFIID riid, void **ppvObject) {
  return D3D9Logged(&this->device_->trace(), "IDirect3DStateBlock9", "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DStateBlock9)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9StateBlock::Capture() {
  return D3D9Logged(&this->device_->trace(), "IDirect3DStateBlock9", "Capture", 0, this, [&]() -> HRESULT {
    if (device_->recordingStateBlock())
      return D3DERR_INVALIDCALL;
    D3D9CopyState(mask_, device_->state(), state_);
    return D3D_OK;
  });
}

HRESULT STDMETHODCALLTYPE
MTLD3D9StateBlock::Apply() {
  return D3D9Logged(&this->device_->trace(), "IDirect3DStateBlock9", "Apply", 0, this, [&]() -> HRESULT {
    if (device_->recordingStateBlock())
      return D3DERR_INVALIDCALL;
    D3D9CopyState(mask_, state_, device_->state());
    return D3D_OK;
  });
}

} // namespace dxmt

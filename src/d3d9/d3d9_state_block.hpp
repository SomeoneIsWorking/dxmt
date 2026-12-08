#pragma once

#include "d3d9_device_child.hpp"
#include "d3d9_state.hpp"

namespace dxmt {

// A saved part of the device state: the parts in its mask. CreateStateBlock captures one at
// once; BeginStateBlock/EndStateBlock record the setters called in between.
class MTLD3D9StateBlock final : public MTLD3D9DeviceChild<IDirect3DStateBlock9> {
public:
  MTLD3D9StateBlock(MTLD3D9Device *device, const D3D9StateMask &mask);

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;
  HRESULT STDMETHODCALLTYPE
  GetDevice(IDirect3DDevice9 **ppDevice) override {
    return MTLD3D9DeviceChild::GetDevice(ppDevice);
  }
  HRESULT STDMETHODCALLTYPE Capture() override;
  HRESULT STDMETHODCALLTYPE Apply() override;

  D3D9StateMask &
  mask() {
    return mask_;
  }

  D3D9State &
  state() {
    return state_;
  }

private:
  D3D9StateMask mask_;
  D3D9State state_;
};

} // namespace dxmt

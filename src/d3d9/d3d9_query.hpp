#pragma once

#include "d3d9_device_child.hpp"
#include "dxmt_occlusion_query.hpp"

namespace dxmt {

// A question to the GPU: has it got this far, how many pixels were visible, what time was it.
class MTLD3D9Query final : public MTLD3D9DeviceChild<IDirect3DQuery9> {
public:
  MTLD3D9Query(MTLD3D9Device *device, D3DQUERYTYPE type);
  ~MTLD3D9Query();

  static bool supported(D3DQUERYTYPE type);

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;
  HRESULT STDMETHODCALLTYPE
  GetDevice(IDirect3DDevice9 **ppDevice) override {
    return MTLD3D9DeviceChild::GetDevice(ppDevice);
  }
  D3DQUERYTYPE STDMETHODCALLTYPE GetType() override;
  DWORD STDMETHODCALLTYPE GetDataSize() override;
  HRESULT STDMETHODCALLTYPE Issue(DWORD dwIssueFlags) override;
  HRESULT STDMETHODCALLTYPE GetData(void *pData, DWORD dwSize, DWORD dwGetDataFlags) override;

private:
  enum class State { Created, Counting, Issued };

  void begin();
  void end();

  D3DQUERYTYPE type_;
  State state_ = State::Created;
  // the command chunk that ends the query: its result is final once the GPU has run it
  uint64_t end_seq_ = 0;
  Rc<VisibilityResultQuery> visible_;
  Rc<TimestampQuery> timestamp_;
};

} // namespace dxmt

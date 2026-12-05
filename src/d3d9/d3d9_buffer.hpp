#pragma once

#include "d3d9_device_child.hpp"
#include "dxmt_buffer.hpp"
#include "rc/util_rc_ptr.hpp"

namespace dxmt {

/*
 * A vertex buffer in CPU-visible Metal memory. Lock hands out that memory
 * directly. Without D3DLOCK_DISCARD or D3DLOCK_NOOVERWRITE, Lock waits for
 * the GPU to finish the last command chunk that used the buffer. DISCARD
 * swaps in a fresh allocation instead (old one is freed once the GPU is done).
 */
class MTLD3D9VertexBuffer final : public MTLD3D9Resource<IDirect3DVertexBuffer9> {
public:
  MTLD3D9VertexBuffer(MTLD3D9Device *device, const D3DVERTEXBUFFER_DESC &desc);

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  D3DRESOURCETYPE STDMETHODCALLTYPE
  GetType() override {
    return D3DRTYPE_VERTEXBUFFER;
  }

  HRESULT STDMETHODCALLTYPE Lock(UINT OffsetToLock, UINT SizeToLock, void **ppbData, DWORD Flags) override;
  HRESULT STDMETHODCALLTYPE Unlock() override;
  HRESULT STDMETHODCALLTYPE GetDesc(D3DVERTEXBUFFER_DESC *pDesc) override;

  Rc<Buffer>
  buffer() const {
    return buffer_;
  }

  /* records that the command chunk with this sequence id reads the buffer */
  void
  markUsed(uint64_t seq_id) {
    last_used_seq_ = seq_id;
  }

private:
  Flags<BufferAllocationFlag> allocationFlags() const;

  D3DVERTEXBUFFER_DESC desc_;
  Rc<Buffer> buffer_;
  /* the allocation the CPU writes to; the encode thread switches the buffer
     over to it (Buffer::rename) in command order */
  Rc<BufferAllocation> immediate_;
  uint64_t last_used_seq_ = 0;
  uint32_t lock_count_ = 0;
};

} // namespace dxmt

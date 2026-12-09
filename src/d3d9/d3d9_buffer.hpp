#pragma once

#include "d3d9_device_child.hpp"
#include "dxmt_buffer.hpp"
#include "d3d9_trace.hpp"
#include "rc/util_rc_ptr.hpp"

namespace dxmt {

/*
 * A vertex or index buffer in CPU-visible Metal memory. Lock hands out that memory directly.
 * Without D3DLOCK_DISCARD or D3DLOCK_NOOVERWRITE, Lock waits for the GPU to finish the last
 * command chunk that used the buffer. DISCARD swaps in a fresh allocation instead (the old one
 * is freed once the GPU is done).
 */
template <typename Interface, typename Desc> class MTLD3D9Buffer final : public MTLD3D9Resource<Interface> {
public:
  MTLD3D9Buffer(MTLD3D9Device *device, const Desc &desc);

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override;

  D3DRESOURCETYPE STDMETHODCALLTYPE
  GetType() override {
    return desc_.Type;
  }

  HRESULT STDMETHODCALLTYPE Lock(UINT OffsetToLock, UINT SizeToLock, void **ppbData, DWORD Flags) override;
  HRESULT STDMETHODCALLTYPE Unlock() override;
  HRESULT STDMETHODCALLTYPE GetDesc(Desc *pDesc) override;

  const Desc &
  desc() const {
    return desc_;
  }

  Rc<Buffer>
  buffer() const {
    return buffer_;
  }

  // What the CPU last wrote: draws that need the data on the CPU (triangle fans) read it here.
  const uint8_t *
  cpuData() const {
    return reinterpret_cast<const uint8_t *>(immediate_->mappedMemory(0));
  }

  // Records that the command chunk with this sequence id reads the buffer.
  void
  markUsed(uint64_t seq_id) {
    last_used_seq_ = seq_id;
  }

private:
  Flags<BufferAllocationFlag> allocationFlags() const;

  Desc desc_;
  Rc<Buffer> buffer_;
  // the allocation the CPU writes to; the encode thread switches the buffer over to it
  // (Buffer::rename) in command order
  Rc<BufferAllocation> immediate_;
  uint64_t last_used_seq_ = 0;
  uint32_t lock_count_ = 0;
  D3D9Trace::Span held_;
};

using MTLD3D9VertexBuffer = MTLD3D9Buffer<IDirect3DVertexBuffer9, D3DVERTEXBUFFER_DESC>;
using MTLD3D9IndexBuffer = MTLD3D9Buffer<IDirect3DIndexBuffer9, D3DINDEXBUFFER_DESC>;

} // namespace dxmt

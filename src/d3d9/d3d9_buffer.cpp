#include "d3d9_buffer.hpp"
#include "d3d9_device.hpp"

namespace dxmt {

MTLD3D9VertexBuffer::MTLD3D9VertexBuffer(MTLD3D9Device *device, const D3DVERTEXBUFFER_DESC &desc) :
    MTLD3D9Resource(device, desc.Pool),
    desc_(desc) {
  buffer_ = new Buffer(desc.Size, device->mtlDevice());
  immediate_ = buffer_->allocate(allocationFlags());
  auto _ = buffer_->rename(Rc(immediate_));
}

Flags<BufferAllocationFlag>
MTLD3D9VertexBuffer::allocationFlags() const {
  // Shared storage, so the CPU writes go straight to the GPU's copy. On i386
  // the memory has to be placed in the 32-bit address space.
  Flags<BufferAllocationFlag> flags;
#ifdef __i386__
  flags.set(BufferAllocationFlag::CpuPlaced);
#endif
  return flags;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9VertexBuffer::QueryInterface(REFIID riid, void **ppvObject) {
  if (!ppvObject)
    return E_POINTER;
  *ppvObject = nullptr;
  if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) ||
      riid == __uuidof(IDirect3DVertexBuffer9)) {
    *ppvObject = ref(this);
    return S_OK;
  }
  return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9VertexBuffer::Lock(UINT OffsetToLock, UINT SizeToLock, void **ppbData, DWORD Flags) {
  if (!ppbData)
    return D3DERR_INVALIDCALL;
  *ppbData = nullptr;
  if (OffsetToLock > desc_.Size || (SizeToLock && OffsetToLock + SizeToLock > desc_.Size))
    return D3DERR_INVALIDCALL;

  auto &queue = device_->queue();
  if (Flags & D3DLOCK_DISCARD) {
    if (last_used_seq_ > queue.CoherentSeqId()) {
      // The GPU may still read the current allocation: write to a new one and
      // switch the buffer over to it in command order.
      immediate_ = buffer_->allocate(allocationFlags());
      queue.CurrentChunk()->emitcc([buffer = buffer_, allocation = immediate_](ArgumentEncodingContext &) mutable {
        auto _ = buffer->rename(std::move(allocation));
      });
    }
  } else if (!(Flags & D3DLOCK_NOOVERWRITE) && !(Flags & D3DLOCK_READONLY)) {
    if (last_used_seq_ > queue.CoherentSeqId()) {
      if (last_used_seq_ >= queue.CurrentSeqId())
        queue.CommitCurrentChunk();
      queue.WaitCPUFence(last_used_seq_);
    }
  }

  *ppbData = reinterpret_cast<uint8_t *>(immediate_->mappedMemory(0)) + OffsetToLock;
  lock_count_++;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9VertexBuffer::Unlock() {
  if (!lock_count_)
    return D3DERR_INVALIDCALL;
  lock_count_--;
  return D3D_OK;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9VertexBuffer::GetDesc(D3DVERTEXBUFFER_DESC *pDesc) {
  if (!pDesc)
    return D3DERR_INVALIDCALL;
  *pDesc = desc_;
  return D3D_OK;
}

} // namespace dxmt

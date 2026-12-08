#include "d3d9_buffer.hpp"
#include "d3d9_device.hpp"

namespace dxmt {

template <typename Interface, typename Desc>
MTLD3D9Buffer<Interface, Desc>::MTLD3D9Buffer(MTLD3D9Device *device, const Desc &desc) :
    MTLD3D9Resource<Interface>(device, desc.Pool),
    desc_(desc) {
  buffer_ = new Buffer(desc.Size, device->mtlDevice());
  immediate_ = buffer_->allocate(allocationFlags());
  auto _ = buffer_->rename(Rc(immediate_));
}

template <typename Interface, typename Desc>
Flags<BufferAllocationFlag>
MTLD3D9Buffer<Interface, Desc>::allocationFlags() const {
  // Shared storage, so the CPU writes go straight to the GPU's copy. On i386 the memory has to
  // be placed in the 32-bit address space.
  Flags<BufferAllocationFlag> flags;
#ifdef __i386__
  flags.set(BufferAllocationFlag::CpuPlaced);
#endif
  return flags;
}

template <typename Interface, typename Desc>
HRESULT STDMETHODCALLTYPE
MTLD3D9Buffer<Interface, Desc>::QueryInterface(REFIID riid, void **ppvObject) {
  if (!ppvObject)
    return E_POINTER;
  *ppvObject = nullptr;
  if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) || riid == __uuidof(Interface)) {
    *ppvObject = ref(this);
    return S_OK;
  }
  return E_NOINTERFACE;
}

template <typename Interface, typename Desc>
HRESULT STDMETHODCALLTYPE
MTLD3D9Buffer<Interface, Desc>::Lock(UINT OffsetToLock, UINT SizeToLock, void **ppbData, DWORD Flags) {
  if (!ppbData)
    return D3DERR_INVALIDCALL;
  *ppbData = nullptr;
  if (OffsetToLock > desc_.Size || (SizeToLock && OffsetToLock + SizeToLock > desc_.Size))
    return D3DERR_INVALIDCALL;

  auto &queue = this->device_->queue();
  if (Flags & D3DLOCK_DISCARD) {
    if (last_used_seq_ > queue.CoherentSeqId()) {
      // The GPU may still read the current allocation: write to a new one and switch the
      // buffer over to it in command order.
      immediate_ = buffer_->allocate(allocationFlags());
      this->device_->stream().emit([buffer = buffer_,
                                    allocation = immediate_](ArgumentEncodingContext &) mutable {
        auto _ = buffer->rename(std::move(allocation));
      });
    }
  } else if (!(Flags & D3DLOCK_NOOVERWRITE) && !(Flags & D3DLOCK_READONLY)) {
    if (last_used_seq_ > queue.CoherentSeqId()) {
      if (last_used_seq_ >= queue.CurrentSeqId())
        this->device_->stream().commit();
      queue.WaitCPUFence(last_used_seq_);
    }
  }

  *ppbData = reinterpret_cast<uint8_t *>(immediate_->mappedMemory(0)) + OffsetToLock;
  lock_count_++;
  return D3D_OK;
}

template <typename Interface, typename Desc>
HRESULT STDMETHODCALLTYPE
MTLD3D9Buffer<Interface, Desc>::Unlock() {
  if (!lock_count_)
    return D3DERR_INVALIDCALL;
  lock_count_--;
  return D3D_OK;
}

template <typename Interface, typename Desc>
HRESULT STDMETHODCALLTYPE
MTLD3D9Buffer<Interface, Desc>::GetDesc(Desc *pDesc) {
  if (!pDesc)
    return D3DERR_INVALIDCALL;
  *pDesc = desc_;
  return D3D_OK;
}

template class MTLD3D9Buffer<IDirect3DVertexBuffer9, D3DVERTEXBUFFER_DESC>;
template class MTLD3D9Buffer<IDirect3DIndexBuffer9, D3DINDEXBUFFER_DESC>;

} // namespace dxmt

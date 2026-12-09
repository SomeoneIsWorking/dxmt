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
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) || riid == __uuidof(Interface)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

template <typename Interface, typename Desc>
HRESULT STDMETHODCALLTYPE
MTLD3D9Buffer<Interface, Desc>::Lock(UINT OffsetToLock, UINT SizeToLock, void **ppbData, DWORD Flags) {
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "Lock", Flags, this, [&]() -> HRESULT {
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
      this->device_->stream().waitFor(last_used_seq_, "buffer lock");
    }

    *ppbData = reinterpret_cast<uint8_t *>(immediate_->mappedMemory(0)) + OffsetToLock;
    if (!lock_count_++)
      held_.start();
    return D3D_OK;
  });
}

template <typename Interface, typename Desc>
HRESULT STDMETHODCALLTYPE
MTLD3D9Buffer<Interface, Desc>::Unlock() {
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "Unlock", 0, this, [&]() -> HRESULT {
    if (!lock_count_)
      return D3DERR_INVALIDCALL;
    if (!--lock_count_)
      held_.end(this->device_->trace(), D3D9InterfaceName<Interface>, "app writing into a lock");
    return D3D_OK;
  });
}

template <typename Interface, typename Desc>
HRESULT STDMETHODCALLTYPE
MTLD3D9Buffer<Interface, Desc>::GetDesc(Desc *pDesc) {
  return D3D9Logged(&this->device_->trace(), D3D9InterfaceName<Interface>, "GetDesc", 0, this, [&]() -> HRESULT {
    if (!pDesc)
      return D3DERR_INVALIDCALL;
    *pDesc = desc_;
    return D3D_OK;
  });
}

template class MTLD3D9Buffer<IDirect3DVertexBuffer9, D3DVERTEXBUFFER_DESC>;
template class MTLD3D9Buffer<IDirect3DIndexBuffer9, D3DINDEXBUFFER_DESC>;

} // namespace dxmt

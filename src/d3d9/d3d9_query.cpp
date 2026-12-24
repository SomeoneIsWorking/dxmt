#include "d3d9_query.hpp"
#include "com/com_pointer.hpp"
#include "d3d9_device.hpp"
#include <algorithm>
#include <cstring>

namespace dxmt {

// Timestamps come from Metal's GPU clock, in nanoseconds.
inline constexpr uint64_t kTimestampFrequency = 1'000'000'000;

MTLD3D9Query::MTLD3D9Query(MTLD3D9Device *device, D3DQUERYTYPE type) : MTLD3D9DeviceChild(device), type_(type) {}

MTLD3D9Query::~MTLD3D9Query() {
  // the draws that follow must not go on counting for it
  if (state_ == State::Counting)
    end();
}

bool
MTLD3D9Query::supported(D3DQUERYTYPE type) {
  switch (type) {
  case D3DQUERYTYPE_EVENT:
  case D3DQUERYTYPE_OCCLUSION:
  case D3DQUERYTYPE_TIMESTAMP:
  case D3DQUERYTYPE_TIMESTAMPDISJOINT:
  case D3DQUERYTYPE_TIMESTAMPFREQ:
    return true;
  default:
    return false;
  }
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Query::QueryInterface(REFIID riid, void **ppvObject) {
  return D3D9Method(&this->device_->calls(), "IDirect3DQuery9", "QueryInterface", 0, this, [&]() -> HRESULT {
    if (!ppvObject)
      return E_POINTER;
    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DQuery9)) {
      *ppvObject = ref(this);
      return S_OK;
    }
    return E_NOINTERFACE;
  });
}

D3DQUERYTYPE STDMETHODCALLTYPE
MTLD3D9Query::GetType() {
  return type_;
}

DWORD STDMETHODCALLTYPE
MTLD3D9Query::GetDataSize() {
  return type_ == D3DQUERYTYPE_TIMESTAMP || type_ == D3DQUERYTYPE_TIMESTAMPFREQ ? sizeof(uint64_t) : sizeof(DWORD);
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Query::Issue(DWORD dwIssueFlags) {
  return D3D9Method(&this->device_->calls(), "IDirect3DQuery9", "Issue", dwIssueFlags, this, [&]() -> HRESULT {
    if (dwIssueFlags == D3DISSUE_END) {
      end();
      return D3D_OK;
    }
    if (dwIssueFlags != D3DISSUE_BEGIN || (type_ != D3DQUERYTYPE_OCCLUSION && type_ != D3DQUERYTYPE_TIMESTAMPDISJOINT))
      return D3DERR_INVALIDCALL;
    begin();
    return D3D_OK;
  });
}

void
MTLD3D9Query::begin() {
  if (state_ == State::Counting)
    end();
  state_ = State::Counting;
  if (type_ != D3DQUERYTYPE_OCCLUSION)
    return;
  visible_ = new VisibilityResultQuery();
  device_->stream().emit([query = visible_](ArgumentEncodingContext &ctx) mutable {
    ctx.beginVisibilityResultQuery(std::move(query));
  });
}

void
MTLD3D9Query::end() {
  auto &stream = device_->stream();
  switch (type_) {
  case D3DQUERYTYPE_OCCLUSION:
    // an end alone counts nothing
    if (state_ != State::Counting)
      begin();
    stream.emit([query = visible_](ArgumentEncodingContext &ctx) mutable {
      ctx.endVisibilityResultQuery(std::move(query));
    });
    break;
  case D3DQUERYTYPE_TIMESTAMP:
    timestamp_ = new TimestampQuery();
    stream.endPass();
    stream.emit([query = timestamp_](ArgumentEncodingContext &ctx) mutable { ctx.sampleTimestamp(std::move(query)); });
    break;
  default:
    break;
  }
  end_seq_ = stream.queue().CurrentSeqId();
  state_ = State::Issued;
}

HRESULT STDMETHODCALLTYPE
MTLD3D9Query::GetData(void *pData, DWORD dwSize, DWORD dwGetDataFlags) {
  return D3D9Method(&this->device_->calls(), "IDirect3DQuery9", "GetData", dwGetDataFlags, this, [&]() -> HRESULT {
    if (!pData && dwSize)
      return D3DERR_INVALIDCALL;
    if (state_ == State::Counting)
      return S_FALSE;
    // some games ask before they ever issue the query, and wait for an answer
    if (state_ == State::Created)
      end();

    uint64_t value = 0;
    if (type_ == D3DQUERYTYPE_TIMESTAMPFREQ) {
      value = kTimestampFrequency;
    } else if (type_ != D3DQUERYTYPE_TIMESTAMPDISJOINT) {
      auto &queue = device_->stream().queue();
      if (end_seq_ > queue.CoherentSeqId()) {
        // Without D3DGETDATA_FLUSH too: a game may poll without it, and never draw again until it has its answer.
        if (end_seq_ >= queue.CurrentSeqId())
          device_->stream().commit();
        return S_FALSE;
      }
      if (type_ == D3DQUERYTYPE_EVENT)
        value = TRUE;
      else if (type_ == D3DQUERYTYPE_TIMESTAMP)
        timestamp_->getValue(&value);
      else if (visible_->getValue(&value))
        value = std::min<uint64_t>(value, UINT32_MAX);
    }
    if (pData)
      std::memcpy(pData, &value, std::min(dwSize, GetDataSize()));
    return S_OK;
  });
}

} // namespace dxmt

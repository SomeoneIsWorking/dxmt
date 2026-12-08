#pragma once

#include "log/log.hpp"
#include <cstdio>
#include <string>

namespace dxmt {

inline std::string
DDrawHResult(HRESULT hr) {
  char text[16];
  std::snprintf(text, sizeof(text), "0x%08lx", static_cast<unsigned long>(hr));
  return text;
}

inline bool
DDrawTracing() {
  return Logger::logLevel() <= LogLevel::Trace;
}

// Runs a COM method's body: with DXMT_LOG_LEVEL=trace every call is logged, and a failure always is.
// `version` is the interface's (IDirectDrawSurface7's 7), 0 where there is one version.
template <typename Body>
HRESULT
DDrawLogged(const char *iface, int version, const char *method, const void *self, Body &&body) {
  HRESULT hr = body();
  if (FAILED(hr) || DDrawTracing()) {
    std::string name = std::string(iface) + (version ? std::to_string(version) : std::string()) + "::" + method;
    if (FAILED(hr))
      WARN("ddraw: ", name, " ", self, " -> ", DDrawHResult(hr));
    else
      TRACE("ddraw: ", name, " ", self, " -> ", DDrawHResult(hr));
  }
  return hr;
}

} // namespace dxmt

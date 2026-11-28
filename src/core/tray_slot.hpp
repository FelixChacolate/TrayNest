#pragma once

#include <windows.h>
#include <shellapi.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace traynest {

inline std::uint32_t Fnv1a32(std::string_view text) {
  std::uint32_t hash = 0x811C9DC5u;
  for (unsigned char c : text) {
    hash ^= c;
    hash *= 0x01000193u;
  }
  return hash;
}

inline GUID GuidFromRuleId(std::string_view ruleId) {
  const std::uint32_t h = Fnv1a32(ruleId);
  GUID g{};
  g.Data1 = 0x7E4E3574u ^ (h & 0xFFFFFFu);
  g.Data2 = static_cast<WORD>(h & 0xFFFFu);
  g.Data3 = static_cast<WORD>((h >> 16) & 0xFFFFu);
  g.Data4[0] = static_cast<BYTE>(h);
  g.Data4[1] = static_cast<BYTE>(h >> 8);
  g.Data4[2] = static_cast<BYTE>(h >> 16);
  g.Data4[3] = static_cast<BYTE>(h >> 24);
  g.Data4[4] = 0xA1;
  g.Data4[5] = 0xB2;
  g.Data4[6] = 0xC3;
  g.Data4[7] = 0xD4;
  return g;
}

inline UINT StableProxyUidFromRuleId(std::string_view ruleId) {
  return 100u + (Fnv1a32(ruleId) % 29900u);
}

inline bool ForceDeleteTrayNotifyIcon(HWND sinkHwnd, UINT uid, const GUID* guid) {
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.hWnd = sinkHwnd;
  nid.uID = uid;
  if (guid != nullptr) {
    nid.uFlags = NIF_GUID;
    nid.guidItem = *guid;
  }
  return Shell_NotifyIconW(NIM_DELETE, &nid) != FALSE;
}

inline void PurgeTrayNotifySlot(HWND sinkHwnd, UINT uid, const GUID& guid) {
  ForceDeleteTrayNotifyIcon(sinkHwnd, uid, &guid);
  ForceDeleteTrayNotifyIcon(sinkHwnd, uid, nullptr);
}

}  // namespace traynest
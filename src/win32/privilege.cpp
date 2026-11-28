#include "win32/privilege.hpp"

#include <windows.h>
#include <Sddl.h>

namespace traynest {

IntegrityLevel QueryProcessIntegrityLevel() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    return IntegrityLevel::Unknown;
  }

  DWORD size = 0;
  GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &size);
  if (size == 0) {
    CloseHandle(token);
    return IntegrityLevel::Unknown;
  }

  auto* label = static_cast<TOKEN_MANDATORY_LABEL*>(LocalAlloc(LPTR, size));
  if (label == nullptr) {
    CloseHandle(token);
    return IntegrityLevel::Unknown;
  }

  IntegrityLevel level = IntegrityLevel::Unknown;
  if (GetTokenInformation(token, TokenIntegrityLevel, label, size, &size)) {
    const DWORD integrity = *GetSidSubAuthority(
        label->Label.Sid,
        static_cast<DWORD>(*GetSidSubAuthorityCount(label->Label.Sid) - 1));
    if (integrity < 0x1000) {
      level = IntegrityLevel::Low;
    } else if (integrity < 0x2000) {
      level = IntegrityLevel::Medium;
    } else if (integrity < 0x3000) {
      level = IntegrityLevel::High;
    } else {
      level = IntegrityLevel::System;
    }
  }

  LocalFree(label);
  CloseHandle(token);
  return level;
}

}  // namespace traynest
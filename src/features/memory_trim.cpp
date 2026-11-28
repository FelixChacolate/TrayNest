#include "features/memory_trim.hpp"

#include <psapi.h>

namespace traynest {

bool TryTrimProcessWorkingSet(HWND hwnd) {
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid == 0) {
    return false;
  }
  HANDLE proc = OpenProcess(PROCESS_SET_QUOTA | PROCESS_QUERY_INFORMATION, FALSE, pid);
  if (!proc) {
    return false;
  }
  const BOOL ok = EmptyWorkingSet(proc) != FALSE;
  CloseHandle(proc);
  return ok;
}

bool TrimCurrentProcessWorkingSet() {
  return EmptyWorkingSet(GetCurrentProcess()) != FALSE;
}

}  // namespace traynest
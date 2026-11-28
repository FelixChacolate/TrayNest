#include "test_macros.hpp"

#include "features/memory_trim.hpp"

#include <functional>
#include <stdexcept>
#include <vector>

#include <windows.h>

void RegisterMemoryTrimUnitTests() { (void)TestRegistry(); }

TRAYNEST_TEST(MemoryTrimCurrentProcessSucceeds) {
  TRAYNEST_ASSERT(traynest::TrimCurrentProcessWorkingSet());
}

TRAYNEST_TEST(MemoryTrimOwnProcessSucceeds) {
  HWND hwnd = CreateWindowExW(0, L"STATIC", L"TrimProbe", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                CW_USEDEFAULT, 120, 80, nullptr, nullptr, GetModuleHandleW(nullptr),
                                nullptr);
  TRAYNEST_ASSERT(hwnd != nullptr);
  const bool ok = traynest::TryTrimProcessWorkingSet(hwnd);
  DestroyWindow(hwnd);
  TRAYNEST_ASSERT(ok);
}
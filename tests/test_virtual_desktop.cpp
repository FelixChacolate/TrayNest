#include "test_macros.hpp"

#include "win32/virtual_desktop.hpp"

#include <functional>
#include <stdexcept>
#include <vector>

#include <windows.h>

void RegisterVirtualDesktopTests() { (void)TestRegistry(); }

TRAYNEST_TEST(VirtualDesktopAllDesktopsAlwaysManages) {
  HWND desk = GetDesktopWindow();
  TRAYNEST_ASSERT(traynest::ShouldManageWindowOnDesktop(desk, "AllDesktops"));
}

TRAYNEST_TEST(VirtualDesktopCurrentAllowsForeground) {
  HWND fg = GetForegroundWindow();
  if (fg == nullptr) {
    return;
  }
  TRAYNEST_ASSERT(traynest::ShouldManageWindowOnDesktop(fg, "CurrentDesktopOnly"));
}
#pragma once

#include <windows.h>

namespace traynest {

struct WindowPlacementSnapshot {
  WINDOWPLACEMENT placement{};
  bool valid = false;
};

class WindowOps {
 public:
  static WindowPlacementSnapshot CapturePlacement(HWND hwnd);
  static bool HideWindow(HWND hwnd);
  static bool RestoreWindow(HWND hwnd, const WindowPlacementSnapshot& snapshot, bool forceTopmost = true);
  static bool ForceSetForegroundWindow(HWND hwnd);
};

}  // namespace traynest
#pragma once

#include <windows.h>

namespace traynest {

enum class WindowKind { NormalApp, SystemShell, ToolWindow, Invalid };

class WindowClassifier {
 public:
  WindowKind Classify(HWND hwnd) const;
  bool IsManageable(HWND hwnd) const;
};

}  // namespace traynest
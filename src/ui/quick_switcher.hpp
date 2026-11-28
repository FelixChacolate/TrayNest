#pragma once

#include "ui/d2d_context.hpp"

#include <functional>
#include <string>
#include <vector>
#include <windows.h>

namespace traynest::ui {

struct QuickSwitcherEntry {
  HWND hwnd = nullptr;
  std::string exeName;
  std::wstring title;
};

class QuickSwitcher {
 public:
  using RestoreHandler = std::function<void(HWND)>;

  void Show(HWND owner, POINT anchor, std::vector<QuickSwitcherEntry> entries, RestoreHandler restore);
  void Close();
  bool IsOpen() const { return hwnd_ != nullptr; }

 private:
  static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
  void OnPaint();
  int HitTestRow(int y) const;

  HWND hwnd_ = nullptr;
  HWND owner_ = nullptr;
  DWORD shownTick_ = 0;
  std::vector<QuickSwitcherEntry> entries_;
  RestoreHandler restore_;
  D2dContext d2d_;
  int hoveredRow_ = -1;
};

}  // namespace traynest::ui
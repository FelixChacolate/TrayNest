#pragma once

#include <functional>
#include <windows.h>

namespace traynest::ui {

class WindowSpy {
 public:
  using PickHandler = std::function<void(HWND picked)>;

  void BeginPick(HWND owner, PickHandler onPicked);
  void Cancel();
  bool IsActive() const { return hwnd_ != nullptr; }

 private:
  static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
  HWND HwndAtPoint(POINT pt) const;
  void OnPaint();
  void FinishPick(HWND picked);

  HWND hwnd_ = nullptr;
  HWND owner_ = nullptr;
  HWND hover_ = nullptr;
  PickHandler onPicked_;
};

}  // namespace traynest::ui
#pragma once

#include <windows.h>

#include <functional>

namespace traynest {

class ShellWatcher {
 public:
  using FlashHandler = std::function<void(HWND hwnd)>;

  bool Start(HWND sinkHwnd, FlashHandler handler);
  void Stop();
  void OnShellHook(WPARAM event, HWND hwnd);

 private:
  HWND sinkHwnd_ = nullptr;
  FlashHandler handler_;
};

}  // namespace traynest
#include "win32/shell_watcher.hpp"

namespace traynest {

bool ShellWatcher::Start(HWND sinkHwnd, FlashHandler handler) {
  if (sinkHwnd == nullptr) {
    return false;
  }
  sinkHwnd_ = sinkHwnd;
  handler_ = std::move(handler);
  return RegisterShellHookWindow(sinkHwnd_) != FALSE;
}

void ShellWatcher::Stop() {
  if (sinkHwnd_ != nullptr) {
    DeregisterShellHookWindow(sinkHwnd_);
    sinkHwnd_ = nullptr;
  }
}

void ShellWatcher::OnShellHook(WPARAM event, HWND hwnd) {
  if (handler_ == nullptr || hwnd == nullptr) {
    return;
  }
  if (event == HSHELL_FLASH) {
    handler_(hwnd);
  }
}

}  // namespace traynest
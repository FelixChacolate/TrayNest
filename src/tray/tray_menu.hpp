#pragma once

#include <windows.h>

#include <functional>

namespace traynest::tray {

enum class TrayMenuCommand {
  Restore = 1,
  RestoreAll = 2,
  ExitApp = 3,
  ExitDaemon = 4,
  QuickSwitch = 5,
  OpenSettings = 6,
};

class TrayMenu {
 public:
  using Handler = std::function<void(TrayMenuCommand)>;

  explicit TrayMenu(Handler handler);
  ~TrayMenu();

  // hiddenCount:当前已收纳窗口数,用于动态标注「全部恢复 (N)」与灰化空操作项。
  void Show(HWND sinkHwnd, const POINT& screenPt, std::size_t hiddenCount);

 private:
  Handler handler_;
  HMENU menu_ = nullptr;
};

}  // namespace traynest::tray
#include "tray/tray_menu.hpp"

#include "ui/language.hpp"


#include <string>

namespace traynest::tray {
using ui::Tr;

TrayMenu::TrayMenu(Handler handler) : handler_(std::move(handler)) {}

TrayMenu::~TrayMenu() {
  if (menu_ != nullptr) {
    DestroyMenu(menu_);
  }
}

void TrayMenu::Show(HWND sinkHwnd, const POINT& screenPt, std::size_t hiddenCount) {
  if (menu_ != nullptr) {
    DestroyMenu(menu_);
  }
  menu_ = CreatePopupMenu();
  if (menu_ == nullptr) {
    return;
  }
  const std::wstring countSuffix =
      hiddenCount > 0 ? L" (" + std::to_wstring(hiddenCount) + L")" : std::wstring();
  AppendMenuW(menu_, MF_STRING, static_cast<UINT_PTR>(TrayMenuCommand::QuickSwitch),
              (Tr(L"★ 快捷唤起面板", L"Quick restore") + countSuffix).c_str());
  AppendMenuW(menu_, MF_STRING, static_cast<UINT_PTR>(TrayMenuCommand::OpenSettings),
              Tr(L"打开设置中心…", L"Open settings…"));
  AppendMenuW(menu_, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu_,
              MF_STRING | (hiddenCount == 0 ? MF_GRAYED : 0),
              static_cast<UINT_PTR>(TrayMenuCommand::RestoreAll),
              (Tr(L"恢复全部隐藏窗口", L"Restore all hidden windows") + countSuffix).c_str());
  AppendMenuW(menu_, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu_, MF_STRING, static_cast<UINT_PTR>(TrayMenuCommand::ExitDaemon),
              Tr(L"退出 TrayNest(自动恢复)", L"Exit TrayNest"));

  SetForegroundWindow(sinkHwnd);
  const UINT cmd = TrackPopupMenu(menu_, TPM_RIGHTBUTTON | TPM_RETURNCMD, screenPt.x, screenPt.y,
                                  0, sinkHwnd, nullptr);
  PostMessageW(sinkHwnd, WM_NULL, 0, 0);
  if (cmd != 0 && handler_) {
    handler_(static_cast<TrayMenuCommand>(cmd));
  }
}

}  // namespace traynest::tray

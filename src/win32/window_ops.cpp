#include "win32/window_ops.hpp"

namespace traynest {

WindowPlacementSnapshot WindowOps::CapturePlacement(HWND hwnd) {
  WindowPlacementSnapshot snap;
  snap.placement.length = sizeof(WINDOWPLACEMENT);
  if (GetWindowPlacement(hwnd, &snap.placement)) {
    snap.valid = true;
    // 关键修正:收纳常发生在「用户刚点了最小化」之后,此时 showCmd 是
    // SW_SHOWMINIMIZED。若原样保存,恢复路径 SetWindowPlacement 会把窗口
    // 直接“恢复到最小化”——表现为点托盘图标后窗口没有正常回来(只是从
    // 隐藏变成任务栏里一条最小化)。归一为 SW_SHOWNORMAL,由
    // WPF_RESTORETOMAXIMIZED 标志决定恢复成普通还是最大化。
    if (snap.placement.showCmd == SW_SHOWMINIMIZED || snap.placement.showCmd == SW_MINIMIZE ||
        snap.placement.showCmd == SW_HIDE || snap.placement.showCmd == SW_FORCEMINIMIZE) {
      snap.placement.showCmd = SW_SHOWNORMAL;
    }
  }
  return snap;
}

bool WindowOps::HideWindow(HWND hwnd) {
  ShowWindow(hwnd, SW_HIDE);
  return IsWindow(hwnd) && !IsWindowVisible(hwnd);
}

bool WindowOps::RestoreWindow(HWND hwnd, const WindowPlacementSnapshot& snapshot,
                              bool activate) {
  if (!IsWindow(hwnd)) {
    return false;
  }
  if (snapshot.valid) {
    auto placement = snapshot.placement;
    const bool maximize = placement.showCmd == SW_SHOWMAXIMIZED ||
                          (placement.flags & WPF_RESTORETOMAXIMIZED) != 0;
    placement.showCmd = maximize ? SW_SHOWMAXIMIZED : SW_SHOWNOACTIVATE;
    SetWindowPlacement(hwnd, &placement);
  }
  if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
    ShowWindow(hwnd, SW_RESTORE);
  }
  if (activate) {
    ForceSetForegroundWindow(hwnd);
  }
  return IsWindowVisible(hwnd) && !IsIconic(hwnd);
}

bool WindowOps::ForceSetForegroundWindow(HWND hwnd) {
  if (SetForegroundWindow(hwnd)) {
    return true;
  }
  FLASHWINFO flash{sizeof(flash), hwnd, FLASHW_TRAY, 2, 0};
  FlashWindowEx(&flash);
  return false;
}

}  // namespace traynest

#include "win32/window_classifier.hpp"

#include "core/strings.hpp"

#include <array>
#include <string>

namespace traynest {
namespace {

bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    wchar_t ca = a[i];
    wchar_t cb = b[i];
    if (ca >= L'A' && ca <= L'Z') {
      ca = static_cast<wchar_t>(ca - L'A' + L'a');
    }
    if (cb >= L'A' && cb <= L'Z') {
      cb = static_cast<wchar_t>(cb - L'A' + L'a');
    }
    if (ca != cb) {
      return false;
    }
  }
  return true;
}

bool IsShellClass(std::wstring_view cls) {
  static constexpr std::array<const wchar_t*, 10> kClasses = {
      L"Shell_TrayWnd",         L"Shell_SecondaryTrayWnd", L"Progman",
      L"WorkerW",               L"NotifyIconOverflowWindow",
      L"TopLevelWindowForOverflowXamlIsland", L"TaskManagerWindow",
      L"Windows.UI.Core.CoreWindow", L"MultitaskingViewFrame",
      L"XamlExplorerHostIslandWindow"};
  for (const wchar_t* c : kClasses) {
    if (EqualsIgnoreCase(cls, c)) {
      return true;
    }
  }
  // sink 类名带实例命名空间后缀(测试隔离:TrayNestMessageSinkTest)。
  return cls.starts_with(L"TrayNestMessageSink") || cls.starts_with(L"TrayGuardMessageSink");
}

}  // namespace

WindowKind WindowClassifier::Classify(HWND hwnd) const {
  if (hwnd == nullptr || !IsWindow(hwnd)) {
    return WindowKind::Invalid;
  }
  if (!IsWindowVisible(hwnd)) {
    return WindowKind::Invalid;
  }

  wchar_t cls[256] = {};
  if (GetClassNameW(hwnd, cls, 256) <= 0) {
    return WindowKind::Invalid;
  }
  if (IsShellClass(cls)) {
    return WindowKind::SystemShell;
  }

  const auto style = static_cast<LONG>(GetWindowLongPtrW(hwnd, GWL_STYLE));
  const auto exStyle = static_cast<LONG>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
  if ((exStyle & WS_EX_TOOLWINDOW) != 0) {
    return WindowKind::ToolWindow;
  }
  if ((style & WS_CHILD) != 0) {
    return WindowKind::Invalid;
  }

  return WindowKind::NormalApp;
}

bool WindowClassifier::IsManageable(HWND hwnd) const {
  return Classify(hwnd) == WindowKind::NormalApp;
}

}  // namespace traynest
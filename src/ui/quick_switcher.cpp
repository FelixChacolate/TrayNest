#include "ui/quick_switcher.hpp"

#include "ui/language.hpp"

#include "core/strings.hpp"
#include "ui/widgets.hpp"

#include <algorithm>
#include <dwmapi.h>
#include <windowsx.h>

namespace traynest::ui {
namespace {

constexpr wchar_t kClass[] = L"TrayNestQuickSwitcher";
constexpr int kRowHeight = 48;
constexpr int kHeaderHeight = 44;
constexpr int kFooterHeight = 36;
constexpr int kWidth = 488;
constexpr int kPadding = 12;

}  // namespace

void QuickSwitcher::Show(HWND owner, POINT anchor, std::vector<QuickSwitcherEntry> entries,
                         RestoreHandler restore) {
  Close();
  owner_ = owner;
  entries_ = std::move(entries);
  restore_ = std::move(restore);

  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    registered = true;
  }

  const int rows = std::max(1, static_cast<int>(entries_.size()));
  const int height = std::min(560, kHeaderHeight + rows * kRowHeight + kFooterHeight + kPadding * 2);
  int x = anchor.x - kWidth / 2;
  int y = anchor.y - height - 16;
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  x = static_cast<int>(std::clamp(static_cast<LONG>(x), static_cast<LONG>(work.left + 8),
                                   static_cast<LONG>(work.right - kWidth - 8)));
  y = static_cast<int>(std::clamp(static_cast<LONG>(y), static_cast<LONG>(work.top + 8),
                                   static_cast<LONG>(work.bottom - height - 8)));

  hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, L"TrayNest Quick Switcher",
                          WS_POPUP, x, y, kWidth, height, owner, nullptr,
                          GetModuleHandleW(nullptr), this);
  if (!hwnd_) {
    return;
  }
  BOOL darkAttr = FALSE;
  DwmSetWindowAttribute(hwnd_, 20, &darkAttr, sizeof(darkAttr));
  int corner = DWMWCP_ROUND;
  DwmSetWindowAttribute(hwnd_, 33, &corner, sizeof(corner));
  d2d_.Initialize(hwnd_);
  shownTick_ = GetTickCount();
  hoveredRow_ = -1;
  ShowWindow(hwnd_, SW_SHOW);
  SetForegroundWindow(hwnd_);
}

void QuickSwitcher::Close() {
  if (hwnd_ == nullptr) {
    return;
  }
  d2d_.Shutdown();
  DestroyWindow(hwnd_);
  hwnd_ = nullptr;
  entries_.clear();
  restore_ = nullptr;
  hoveredRow_ = -1;
}

int QuickSwitcher::HitTestRow(int y) const {
  const int localY = y - kHeaderHeight;
  if (localY < 0) {
    return -1;
  }
  return localY / kRowHeight;
}

void QuickSwitcher::OnPaint() {
  PAINTSTRUCT ps;
  BeginPaint(hwnd_, &ps);
  d2d_.BeginDraw();
  d2d_.Clear(0.98f, 0.98f, 0.99f, 0.98f);

  const float tr = 0.10f;
  const float tg = 0.12f;
  const float tb = 0.18f;
  d2d_.DrawText(Tr(L"找回藏在托盘的窗口", L"Restore a window from the tray"), static_cast<float>(kPadding), 10.0f, 360.0f, 28.0f, 15.0f, tr, tg,
                tb, true);
  d2d_.DrawText(Tr(L"点一行或右侧「点我找回」· 点外面关闭", L"Select a window to restore it. Click outside to dismiss."), static_cast<float>(kPadding), 28.0f, 420.0f, 20.0f,
                11.0f, 0.42f, 0.44f, 0.48f, false);

  if (entries_.empty()) {
    d2d_.DrawText(Tr(L"（当前没有隐藏在托盘的窗口）", L"No windows in the tray."), static_cast<float>(kPadding),
                  static_cast<float>(kHeaderHeight) + 10.0f, 420.0f, 40.0f, 13.0f, 0.45f,
                  0.48f, 0.52f, false);
  } else {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
      const float rowY = static_cast<float>(kHeaderHeight + static_cast<int>(i) * kRowHeight);
      const auto& e = entries_[i];
      std::wstring title = e.title.empty() ? Tr(L"(无标题)", L"(Untitled)") : e.title;
      std::wstring subtitle;
      if (!e.exeName.empty()) {
        subtitle = traynest::Utf8ToWide(e.exeName);
      }
      DrawOverviewAppCard(d2d_, static_cast<float>(kPadding) - 4.0f, rowY + 2.0f,
                          static_cast<float>(kWidth - kPadding * 2),
                          static_cast<float>(kRowHeight - 6), title.c_str(), subtitle.c_str(),
                          static_cast<int>(i) == hoveredRow_, false, Tr(L"点我找回", L"Restore"));
    }
  }

  RECT rc{};
  GetClientRect(hwnd_, &rc);
  const float footerY = static_cast<float>(rc.bottom - kFooterHeight);
  DrawSectionDivider(d2d_, static_cast<float>(kPadding), footerY - 4.0f,
                     static_cast<float>(kWidth - kPadding * 2), 0.82f,
                     0.86f, 0.90f, 0.75f);
  std::wstring footer =
      Tr(L"隐藏中: ", L"In tray: ") + std::to_wstring(entries_.size()) + Tr(L"  ·  Esc 关闭", L"  ·  Esc to close");
  d2d_.DrawText(footer.c_str(), static_cast<float>(kPadding), footerY + 8.0f, 420.0f, 24.0f, 12.0f,
                0.42f, 0.45f, 0.48f, false);
  d2d_.EndDraw();
  EndPaint(hwnd_, &ps);
}

LRESULT CALLBACK QuickSwitcher::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  QuickSwitcher* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
    self = reinterpret_cast<QuickSwitcher*>(cs->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    self->hwnd_ = hwnd;
    return TRUE;
  }
  self = reinterpret_cast<QuickSwitcher*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_PAINT:
      if (self) {
        self->OnPaint();
      }
      return 0;
    case WM_MOUSEMOVE:
      if (self) {
        const int row = self->HitTestRow(GET_Y_LPARAM(lp));
        if (row != self->hoveredRow_) {
          self->hoveredRow_ = row;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
      }
      return 0;
    case WM_LBUTTONUP:
      if (self) {
        const int row = self->HitTestRow(GET_Y_LPARAM(lp));
        if (row >= 0 && row < static_cast<int>(self->entries_.size()) && self->restore_) {
          self->restore_(self->entries_[static_cast<std::size_t>(row)].hwnd);
          self->Close();
          return 0;
        }
      }
      break;
    case WM_ACTIVATE:
      if (LOWORD(wp) == WA_INACTIVE && self) {
        if (GetTickCount() - self->shownTick_ < 500) {
          return 0;
        }
        const HWND fg = GetForegroundWindow();
        if (fg == hwnd || fg == self->owner_) {
          return 0;
        }
        self->Close();
        return 0;
      }
      break;
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE && self) {
        self->Close();
        return 0;
      }
      break;
    case WM_DESTROY:
      if (self) {
        self->d2d_.Shutdown();
        self->hwnd_ = nullptr;
      }
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace traynest::ui
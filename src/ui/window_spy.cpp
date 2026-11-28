#include "ui/window_spy.hpp"

#include "ui/language.hpp"

#include "win32/window_classifier.hpp"

#include <utility>
#include <windowsx.h>

namespace traynest::ui {
namespace {

constexpr wchar_t kClass[] = L"TrayNestWindowSpy";

bool RectOnScreen(const RECT& rc) {
  return rc.right > rc.left && rc.bottom > rc.top;
}

}  // namespace

HWND WindowSpy::HwndAtPoint(POINT pt) const {
  HWND hit = WindowFromPoint(pt);
  if (hit == nullptr || hit == hwnd_) {
    return nullptr;
  }
  HWND root = GetAncestor(hit, GA_ROOT);
  if (root == nullptr || root == owner_) {
    return nullptr;
  }
  traynest::WindowClassifier clf;
  if (clf.Classify(root) == traynest::WindowKind::NormalApp) {
    return root;
  }
  return nullptr;
}

void WindowSpy::BeginPick(HWND owner, PickHandler onPicked) {
  Cancel();
  owner_ = owner;
  onPicked_ = std::move(onPicked);

  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    RegisterClassW(&wc);
    registered = true;
  }

  const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
  const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
  const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
  const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);

  hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT,
                          kClass,
                          L"TrayNest Window Spy", WS_POPUP, vx, vy, vw, vh, owner, nullptr,
                          GetModuleHandleW(nullptr), this);
  if (!hwnd_) {
    return;
  }
  SetLayeredWindowAttributes(hwnd_, 0, 105, LWA_ALPHA);
  ShowWindow(hwnd_, SW_SHOW);
  SetForegroundWindow(hwnd_);
  SetCapture(hwnd_);
}

void WindowSpy::Cancel() {
  if (hwnd_ == nullptr) {
    return;
  }
  const HWND window = std::exchange(hwnd_, nullptr);
  if (GetCapture() == window) {
    ReleaseCapture();
  }
  DestroyWindow(window);
  hover_ = nullptr;
  onPicked_ = nullptr;
}

void WindowSpy::FinishPick(HWND picked) {
  PickHandler cb = std::move(onPicked_);
  Cancel();
  if (cb) {
    cb(IsWindow(picked) ? picked : nullptr);
  }
}

void WindowSpy::OnPaint() {
  PAINTSTRUCT ps;
  HDC hdc = BeginPaint(hwnd_, &ps);
  RECT rc{};
  GetClientRect(hwnd_, &rc);
  HBRUSH dim = CreateSolidBrush(RGB(232, 240, 251));
  FillRect(hdc, &rc, dim);
  DeleteObject(dim);

  if (hover_ != nullptr && IsWindow(hover_)) {
    RECT wr{};
    if (GetWindowRect(hover_, &wr)) {
      POINT tl{wr.left, wr.top};
      ScreenToClient(hwnd_, &tl);
      POINT br{wr.right, wr.bottom};
      ScreenToClient(hwnd_, &br);
      RECT highlight{tl.x, tl.y, br.x, br.y};
      if (RectOnScreen(highlight)) {
        HPEN pen = CreatePen(PS_SOLID, 3, RGB(56, 132, 255));
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, highlight.left, highlight.top, highlight.right, highlight.bottom);
        SelectObject(hdc, oldBrush);
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
      }
    }
  }

  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, RGB(20, 40, 75));
  RECT tip{16, 16, rc.right - 16, 64};
  DrawTextW(hdc, Tr(L"点击要识别的应用窗口，按 Esc 取消", L"Click an app window or press Esc to cancel"), -1, &tip,
            DT_LEFT | DT_NOPREFIX);
  EndPaint(hwnd_, &ps);
}

LRESULT CALLBACK WindowSpy::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  WindowSpy* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
    self = reinterpret_cast<WindowSpy*>(cs->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    self->hwnd_ = hwnd;
    return TRUE;
  }
  self = reinterpret_cast<WindowSpy*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_PAINT:
      if (self) {
        self->OnPaint();
      }
      return 0;
    case WM_MOUSEMOVE:
      if (self) {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(hwnd, &pt);
        HWND h = self->HwndAtPoint(pt);
        if (h != self->hover_) {
          self->hover_ = h;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
      }
      return 0;
    case WM_LBUTTONUP:
      if (self) {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(hwnd, &pt);
        HWND picked = self->HwndAtPoint(pt);
        self->FinishPick(picked);
        return 0;
      }
      break;
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE && self) {
        self->FinishPick(nullptr);
        return 0;
      }
      break;
    case WM_CAPTURECHANGED:
      if (self && GetCapture() != hwnd) {
        self->FinishPick(nullptr);
        return 0;
      }
      break;
    case WM_DESTROY:
      if (self) {
        self->hwnd_ = nullptr;
        self->hover_ = nullptr;
      }
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace traynest::ui
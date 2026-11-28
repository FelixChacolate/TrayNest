#include "win32/input_hooks.hpp"

#include "core/strings.hpp"
#include "win32/window_classifier.hpp"

#include <chrono>
#include <filesystem>

namespace traynest {
namespace {

std::atomic<std::uint64_t> g_lastMouseUs{0};

bool ShiftPressed() { return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0; }

bool PointInRect(const RECT& rc, POINT pt) {
  return pt.x >= rc.left && pt.x <= rc.right && pt.y >= rc.top && pt.y <= rc.bottom;
}

WindowFacts FactsForHwnd(HWND hwnd) {
  WindowFacts facts;
  wchar_t cls[256]{};
  wchar_t title[512]{};
  GetClassNameW(hwnd, cls, 256);
  GetWindowTextW(hwnd, title, 512);
  facts.windowClass = cls;
  facts.title = title;
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (proc) {
    wchar_t path[MAX_PATH]{};
    DWORD size = MAX_PATH;
    if (QueryFullProcessImageNameW(proc, 0, path, &size)) {
      facts.exeFullPath = path;
      facts.exeName = std::filesystem::path(path).filename().wstring();
    }
    CloseHandle(proc);
  }
  return facts;
}

bool WithinCaptionBand(HWND hwnd, const RECT& window, POINT point) {
  const UINT dpi = GetDpiForWindow(hwnd);
  const int height = std::max(32, MulDiv(56, static_cast<int>(dpi), 96));
  return point.y >= window.top && point.y < window.top + height;
}

bool StandardCloseBounds(HWND hwnd, const RECT& window, RECT& button) {
  const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  if ((style & WS_CAPTION) != WS_CAPTION || (style & WS_SYSMENU) == 0) {
    return false;
  }
  const UINT dpi = GetDpiForWindow(hwnd);
  const int frame = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) +
                    GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
  const int width = MulDiv(46, static_cast<int>(dpi), 96);
  const int height = MulDiv(30, static_cast<int>(dpi), 96);
  button = {window.right - frame - width, window.top + frame, window.right - frame,
            window.top + frame + height};
  return true;
}

bool PointInRectTolerance(RECT rc, POINT pt, int tol = 4) {
  rc.left -= tol;
  rc.top -= tol;
  rc.right += tol;
  rc.bottom += tol;
  return PtInRect(&rc, pt) != FALSE;
}

bool ModifierListed(const std::vector<std::string>& mods, const char* name) {
  for (const auto& m : mods) {
    if (ToLowerAscii(m) == ToLowerAscii(name)) {
      return true;
    }
  }
  return false;
}

bool HotkeySpecMatches(const HotkeySpec& hk, DWORD vk, int defaultCtrlAltVk) {
  if (hk.vk == 0 && hk.modifiers.empty() && defaultCtrlAltVk != 0) {
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    return ctrl && alt && static_cast<int>(vk) == defaultCtrlAltVk;
  }
  const bool wantCtrl = ModifierListed(hk.modifiers, "Ctrl");
  const bool wantAlt = ModifierListed(hk.modifiers, "Alt");
  const bool wantShift = ModifierListed(hk.modifiers, "Shift");
  const bool wantWin = ModifierListed(hk.modifiers, "Win");
  const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
  const bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
  const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
  const bool win = (GetAsyncKeyState(VK_LWIN) & 0x8000) != 0 || (GetAsyncKeyState(VK_RWIN) & 0x8000) != 0;
  if (wantCtrl != ctrl || wantAlt != alt || wantShift != shift || wantWin != win) {
    return false;
  }
  return static_cast<int>(vk) == hk.vk;
}

bool BossHotkeyMatches(const GlobalConfig& global, DWORD vk) {
  if (!global.enableBossKey) {
    return false;
  }
  return HotkeySpecMatches(global.bossKey, vk, 'Z');
}

bool GlobalMinHotkeyMatches(const GlobalConfig& global, DWORD vk) {
  if (!global.enableGlobalHotkey) {
    return false;
  }
  return HotkeySpecMatches(global.globalMinimizeHotkey, vk, 'M');
}

bool ForegroundIsFullscreen() {
  HWND fg = GetForegroundWindow();
  if (fg == nullptr) {
    return false;
  }
  RECT wr{};
  if (!GetWindowRect(fg, &wr)) {
    return false;
  }
  HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{sizeof(mi)};
  if (!GetMonitorInfoW(mon, &mi)) {
    return false;
  }
  const RECT& m = mi.rcMonitor;
  return wr.left <= m.left + 2 && wr.top <= m.top + 2 && wr.right >= m.right - 2 &&
         wr.bottom >= m.bottom - 2;
}

HWND TopLevelFromPoint(POINT pt) {
  HWND hwnd = WindowFromPoint(pt);
  HWND walk = hwnd;
  while (walk != nullptr) {
    HWND parent = GetAncestor(walk, GA_ROOT);
    if (parent == walk) {
      hwnd = walk;
      break;
    }
    walk = parent;
  }
  return hwnd;
}

}  // namespace

InputHooks* InputHooks::active_ = nullptr;

DWORD WINAPI InputHooks::HookThreadMain(LPVOID param) {
  auto* self = reinterpret_cast<InputHooks*>(param);
  active_ = self;
  self->mouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, nullptr, 0);
  self->keyboardHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, nullptr, 0);
  MSG msg{};
  PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
  const bool ok = self->mouseHook_ != nullptr && self->keyboardHook_ != nullptr;
  if (self->hooksReadyEvent_ != nullptr) {
    SetEvent(self->hooksReadyEvent_);
  }
  while (ok && GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  if (self->mouseHook_) {
    UnhookWindowsHookEx(self->mouseHook_);
    self->mouseHook_ = nullptr;
  }
  if (self->keyboardHook_) {
    UnhookWindowsHookEx(self->keyboardHook_);
    self->keyboardHook_ = nullptr;
  }
  if (active_ == self) {
    active_ = nullptr;
  }
  return 0;
}

bool InputHooks::Start(HWND notifyHwnd, std::shared_ptr<const RuleMatcher> matcher, ProbeWorker* probe,
                       const GlobalConfig& global, InterceptHandler intercept, BossKeyHandler boss,
                       AltF4Handler altF4, GlobalMinimizeHandler globalMin) {
  if (hookThread_ != nullptr) {
    return false;
  }
  notifyHwnd_ = notifyHwnd;
  UpdateConfig(std::move(matcher), global);
  probe_ = probe;
  intercept_ = std::move(intercept);
  boss_ = std::move(boss);
  altF4_ = std::move(altF4);
  globalMin_ = std::move(globalMin);

  hooksReadyEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (hooksReadyEvent_ == nullptr) {
    return false;
  }
  hookThread_ = CreateThread(nullptr, 0, HookThreadMain, this, 0, &hookThreadId_);
  if (hookThread_ == nullptr) {
    CloseHandle(hooksReadyEvent_);
    hooksReadyEvent_ = nullptr;
    return false;
  }
  const DWORD wait = WaitForSingleObject(hooksReadyEvent_, INFINITE);
  CloseHandle(hooksReadyEvent_);
  hooksReadyEvent_ = nullptr;
  return wait == WAIT_OBJECT_0;
}

void InputHooks::UpdateConfig(std::shared_ptr<const RuleMatcher> matcher,
                              const GlobalConfig& global) {
  config_.store(std::make_shared<const ConfigSnapshot>(ConfigSnapshot{std::move(matcher), global}));
}

void InputHooks::SetBossHandledByRegisterHotKey(bool handledByRegisterHotKey) {
  bossRegisterHotKey_ = handledByRegisterHotKey;
}

void InputHooks::SetGlobalMinHandledByRegisterHotKey(bool handledByRegisterHotKey) {
  globalMinRegisterHotKey_ = handledByRegisterHotKey;
}

void InputHooks::Stop() {
  if (hookThreadId_ != 0) {
    PostThreadMessageW(hookThreadId_, WM_QUIT, 0, 0);
  }
  if (hookThread_ != nullptr) {
    WaitForSingleObject(hookThread_, INFINITE);
    CloseHandle(hookThread_);
    hookThread_ = nullptr;
    hookThreadId_ = 0;
  }
  mouseHook_ = nullptr;
  keyboardHook_ = nullptr;
}

std::uint64_t InputHooks::LastMouseCallbackMicros() { return g_lastMouseUs.load(); }

void InputHooks::RecordSelfTestTimingSample() {
  const auto start = std::chrono::steady_clock::now();
  volatile int sink = 0;
  for (int i = 0; i < 16; ++i) {
    sink += i;
  }
  const auto end = std::chrono::steady_clock::now();
  const auto us = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
  g_lastMouseUs.store(std::max<std::uint64_t>(us, 1));
}

LRESULT CALLBACK InputHooks::LowLevelMouseProc(int code, WPARAM wParam, LPARAM lParam) {
  const auto start = std::chrono::steady_clock::now();
  if (code >= 0 && active_ != nullptr) {
    const auto config = active_->config_.load();
    const auto* ms = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
    const bool isDown = wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN;
    const bool isUp = wParam == WM_LBUTTONUP || wParam == WM_RBUTTONUP;

    if (isUp && active_->pending_.active) {
      const bool lUp = wParam == WM_LBUTTONUP;
      const bool rUp = wParam == WM_RBUTTONUP;
      const bool matching =
          (active_->pending_.downMsg == WM_LBUTTONDOWN && lUp) ||
          (active_->pending_.downMsg == WM_RBUTTONDOWN && rUp);
      if (matching) {
        const POINT pt = ms->pt;
        const bool shiftBypass =
            config->global.shiftBypassModifier && ShiftPressed();
        if (!shiftBypass &&
            !(config->global.respectFullscreenDnd && ForegroundIsFullscreen()) &&
            PointInRectTolerance(active_->pending_.buttonRect, pt) &&
            IsWindow(active_->pending_.hwnd) && active_->intercept_) {
          active_->intercept_(active_->pending_.hwnd, active_->pending_.hit);
        }
        active_->pending_ = {};
        const auto end = std::chrono::steady_clock::now();
        g_lastMouseUs = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
        return 1;
      }
    }

    if ((isDown || wParam == WM_MOUSEMOVE) && !active_->pending_.active) {
      const POINT pt = ms->pt;
      const HWND hwnd = TopLevelFromPoint(pt);
      RECT window{};
      DWORD pid = 0;
      if (hwnd && hwnd != active_->notifyHwnd_ && GetWindowRect(hwnd, &window) &&
          WithinCaptionBand(hwnd, window, pt) &&
          GetWindowThreadProcessId(hwnd, &pid) != 0 && pid != GetCurrentProcessId()) {
        TitlebarCacheEntry cache;
        const bool cached = active_->probe_ && active_->probe_->TryReadCache(hwnd, &cache) &&
                            EqualRect(&window, &cache.windowRect);
        if (!cached && active_->probe_) {
          active_->probe_->RequestProbe(hwnd, pt);
        }
        if (isDown && !(config->global.shiftBypassModifier && ShiftPressed()) &&
            !(config->global.respectFullscreenDnd && ForegroundIsFullscreen())) {
          RECT button{};
          TitlebarHit hit = TitlebarHit::None;
          if (wParam == WM_LBUTTONDOWN) {
            const bool hasRect = cached && cache.hasClose ?
                (button = cache.closeRect, true) : StandardCloseBounds(hwnd, window, button);
            if (hasRect && PointInRect(button, pt)) {
              hit = TitlebarHit::Close;
            }
          } else if (cached && cache.hasMin && PointInRect(cache.minRect, pt)) {
            button = cache.minRect;
            hit = TitlebarHit::Minimize;
          }
          if (hit != TitlebarHit::None && active_->intercept_ &&
              WindowClassifier().Classify(hwnd) == WindowKind::NormalApp) {
            const auto match = config->matcher->Match(FactsForHwnd(hwnd));
            if (match && ((hit == TitlebarHit::Close && match->rule->behavior.interceptClose) ||
                          (hit == TitlebarHit::Minimize && config->global.enableGlobalRightClickMin))) {
              active_->pending_ = {hwnd, hit, button, wParam, true};
              const auto elapsed = std::chrono::steady_clock::now() - start;
              g_lastMouseUs = static_cast<std::uint64_t>(
                  std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count());
              return 1;
            }
          }
        }
      }
    }
  }

  const auto end = std::chrono::steady_clock::now();
  g_lastMouseUs =
      static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
  return CallNextHookEx(nullptr, code, wParam, lParam);
}

LRESULT CALLBACK InputHooks::LowLevelKeyboardProc(int code, WPARAM wParam, LPARAM lParam) {
  if (code >= 0 && active_ != nullptr) {
    const auto config = active_->config_.load();
    const auto* ks = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
    const bool keyDown = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;

    if (keyDown && !active_->bossRegisterHotKey_ && active_->boss_ != nullptr &&
        BossHotkeyMatches(config->global, ks->vkCode)) {
      active_->boss_();
      return 1;
    }

    if (keyDown && !active_->globalMinRegisterHotKey_ && active_->globalMin_ != nullptr &&
        GlobalMinHotkeyMatches(config->global, ks->vkCode)) {
      HWND fg = GetForegroundWindow();
      if (fg != nullptr) {
        active_->globalMin_(fg);
        return 1;
      }
    }

    if (keyDown && ks->vkCode == VK_F4 && (GetAsyncKeyState(VK_MENU) & 0x8000)) {
      HWND fg = GetForegroundWindow();
      if (fg != nullptr && config->matcher != nullptr) {
        const auto match = config->matcher->Match(FactsForHwnd(fg));
        if (match && (match->rule->behavior.interceptAltF4 || match->rule->behavior.interceptClose)) {
          if (!(config->global.shiftBypassModifier && ShiftPressed()) && active_->altF4_) {
            active_->altF4_(fg);
            return 1;
          }
        }
      }
    }
  }
  return CallNextHookEx(nullptr, code, wParam, lParam);
}

}  // namespace traynest
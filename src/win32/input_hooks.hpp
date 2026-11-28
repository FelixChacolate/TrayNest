#pragma once

#include "rules/rule_matcher.hpp"
#include "win32/probe_worker.hpp"

#include <atomic>
#include <functional>
#include <memory>

namespace traynest {

enum class TitlebarHit { None, Close, Minimize };

class InputHooks {
 public:
  using InterceptHandler = std::function<void(HWND hwnd, TitlebarHit hit)>;
  using BossKeyHandler = std::function<void()>;
  using AltF4Handler = std::function<void(HWND hwnd)>;
  using GlobalMinimizeHandler = std::function<void(HWND hwnd)>;

  bool Start(HWND notifyHwnd, std::shared_ptr<const RuleMatcher> matcher, ProbeWorker* probe, const GlobalConfig& global,
             InterceptHandler intercept, BossKeyHandler boss, AltF4Handler altF4,
             GlobalMinimizeHandler globalMin);
  void UpdateConfig(std::shared_ptr<const RuleMatcher> matcher, const GlobalConfig& global);
  void SetBossHandledByRegisterHotKey(bool handledByRegisterHotKey);
  void SetGlobalMinHandledByRegisterHotKey(bool handledByRegisterHotKey);
  void Stop();

  static std::uint64_t LastMouseCallbackMicros();
  static void RecordSelfTestTimingSample();

 private:
  static LRESULT CALLBACK LowLevelMouseProc(int code, WPARAM wParam, LPARAM lParam);
  static LRESULT CALLBACK LowLevelKeyboardProc(int code, WPARAM wParam, LPARAM lParam);

  static InputHooks* active_;

  HWND notifyHwnd_ = nullptr;
  struct ConfigSnapshot {
    std::shared_ptr<const RuleMatcher> matcher;
    GlobalConfig global;
  };
  std::atomic<std::shared_ptr<const ConfigSnapshot>> config_;
  ProbeWorker* probe_ = nullptr;
  InterceptHandler intercept_;
  BossKeyHandler boss_;
  AltF4Handler altF4_;
  GlobalMinimizeHandler globalMin_;
  std::atomic<bool> bossRegisterHotKey_{false};
  std::atomic<bool> globalMinRegisterHotKey_{false};

  HHOOK mouseHook_ = nullptr;
  HHOOK keyboardHook_ = nullptr;

  struct PendingClick {
    HWND hwnd = nullptr;
    TitlebarHit hit = TitlebarHit::None;
    RECT buttonRect{};
    WPARAM downMsg = 0;
    bool active = false;
  };
  PendingClick pending_{};

  HANDLE hookThread_ = nullptr;
  DWORD hookThreadId_ = 0;
  HANDLE hooksReadyEvent_ = nullptr;

  static DWORD WINAPI HookThreadMain(LPVOID param);
};

}  // namespace traynest
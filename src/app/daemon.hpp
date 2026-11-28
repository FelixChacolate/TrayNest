#pragma once

#include "features/audio_guard.hpp"
#include "features/watchdog.hpp"
#include "ipc/pipe_server.hpp"
#include "rules/config_model.hpp"
#include "rules/config_store.hpp"
#include "rules/hidden_state.hpp"
#include "rules/rule_matcher.hpp"
#include "tray/tray_manager.hpp"
#include "ui/quick_switcher.hpp"
#include "ui/settings_window.hpp"
#include "win32/input_hooks.hpp"
#include "win32/probe_worker.hpp"
#include "win32/shell_watcher.hpp"
#include "win32/win_event_watcher.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>

namespace traynest {

class TrayNestDaemon {
 public:
  int Run(int argc, wchar_t** argv);
  static TrayNestDaemon* Instance();

  std::string HandleIpcCommand(std::string_view request);
  std::string BuildStatusJson() const;

 private:
  int StartPrimaryInstance(const ipc::ParsedCli& cli);
  void Stop();
  void OnMenuCommand(traynest::tray::TrayMenuCommand cmd, HWND target);
  void OnMinimize(HWND hwnd);
  void OnTitlebarIntercept(HWND hwnd, TitlebarHit hit);
  void OnBossKey();
  void OnAltF4Intercept(HWND hwnd);
  bool HideManagedWindow(HWND hwnd, const AppRule& rule);
  WindowFacts CollectFacts(HWND hwnd) const;
  bool PersistHiddenState();
  void RestoreAllHidden();
  void PumpMsgOnce();
  void OnShellFlash(HWND hwnd);
  void OnWatchdogTimer();
  bool RelaunchWatchedProcess(const AppRule& rule, const std::wstring& imagePath,
                              std::uint32_t* newPid);
  void OnQuickSwitcher();
  void ShowSettingsWindow();
  void ReloadConfigFromDisk();
  void RecoverPersistedHidden();
  bool ImportRuleFile(const std::filesystem::path& path);
  void ImportRuleDialog();
  bool CommitRules(TrayNestConfig next);
  bool AddOrUpdateFriendlyRule(const WindowFacts& facts);
  void ProtectDiscoverableApp(int index);
  void RefreshDiscoverableApps();
  void LoadInspectorForRule(int index);
  void SaveSelectedRuleFromInspector();
  void DeleteSelectedRuleFromInspector();
  void ApplyNestPresetToSelectedRule();
  void DisableNestForRule(int ruleIndex);
  void ChangeLanguage(std::string choice);
  bool SyncLaunchAtStartup(const GlobalConfig& global);
  void PublishMatcher();
  void RestoreUnmanagedWindows();
  void OnIdleTimer();
  void ScanStartupAutoHide();
  void RefreshSettingsUi();
  bool ShouldManageHwnd(HWND hwnd) const;
  void SyncRegisteredHotkeys();

  static LRESULT CALLBACK SinkWndProc(HWND, UINT, WPARAM, LPARAM);
  static constexpr int kBossHotKeyId = 9001;
  static constexpr int kGlobalMinHotKeyId = 9002;

  HWND sinkHwnd_ = nullptr;
  UINT taskbarCreatedMsg_ = 0;
  UINT trayCallbackMessage_ = 0;
  UINT shellHookMsg_ = 0;
  static constexpr UINT_PTR kWatchdogTimerId = 77;
  static constexpr UINT_PTR kIdleHideTimerId = 78;
  TrayNestConfig config_;
  ConfigStore configStore_;
  HiddenStateStore hiddenStore_;
  std::shared_ptr<const RuleMatcher> matcher_;
  TrayManager trayManager_;
  std::unique_ptr<WinEventWatcher> eventWatcher_;
  ProbeWorker probeWorker_;
  InputHooks inputHooks_;
  ShellWatcher shellWatcher_;
  WatchdogRuntime watchdog_;
  bool bossHideActive_ = false;
  bool bossHideMutePass_ = false;
  bool bossHotkeyRegistered_ = false;
  bool globalMinHotkeyRegistered_ = false;
  struct StartupHidePending {
    HWND hwnd = nullptr;
    ULONGLONG readyAtMs = 0;
  };
  std::vector<StartupHidePending> startupHidePending_;
  std::vector<WindowFacts> discoverableApps_;
  traynest::ui::SettingsWindow settingsWindow_;
  traynest::ui::QuickSwitcher quickSwitcher_;
  AudioVolumeGuard audioGuard_;
  std::filesystem::path exeDir_;
  UniqueIcon masterIcon_;
  bool startupRegistrationOk_ = true;
  std::atomic<bool> running_{false};

  static TrayNestDaemon* instance_;
};

}  // namespace traynest
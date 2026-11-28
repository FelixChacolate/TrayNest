#include "app/daemon.hpp"

#include <unordered_set>

#include "app/single_instance.hpp"
#include "core/json.hpp"
#include "core/logger.hpp"
#include "core/paths.hpp"
#include "core/strings.hpp"
#include "core/win32_messages.hpp"
#include "ipc/pipe_server.hpp"
#include "win32/icon_extractor.hpp"
#include "win32/window_classifier.hpp"
#include "win32/window_ops.hpp"
#include "features/memory_trim.hpp"
#include "win32/virtual_desktop.hpp"
#include "features/startup.hpp"
#include "rules/config_store.hpp"

#include <Objbase.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>

#include <dwmapi.h>

#include "ui/language.hpp"

namespace traynest {
using ui::Tr;
namespace {

const std::wstring kSinkClassName = SinkClassName();
inline const wchar_t* SinkClass() { return kSinkClassName.c_str(); }

UINT BossKeyModifiersToModFlags(const HotkeySpec& hk) {
  UINT mod = 0;
  if (hk.vk == 0 && hk.modifiers.empty()) {
    return MOD_CONTROL | MOD_ALT;
  }
  for (const auto& name : hk.modifiers) {
    const std::string lower = ToLowerAscii(name);
    if (lower == "ctrl") {
      mod |= MOD_CONTROL;
    } else if (lower == "alt") {
      mod |= MOD_ALT;
    } else if (lower == "shift") {
      mod |= MOD_SHIFT;
    } else if (lower == "win") {
      mod |= MOD_WIN;
    }
  }
  return mod;
}

UINT BossKeyVirtualKey(const HotkeySpec& hk) {
  if (hk.vk != 0) {
    return static_cast<UINT>(hk.vk);
  }
  return static_cast<UINT>('Z');
}

bool BossKeyUsableWithRegisterHotKey(const HotkeySpec& hk) {
  if (hk.vk == 0) {
    return true;
  }
  for (const auto& name : hk.modifiers) {
    if (ToLowerAscii(name) == "win") {
      return false;
    }
  }
  return true;
}
// 仅当同目录存在测试靶程序(开发/测试环境)才注入内置测试规则,
// 避免把 TrayNestTestTarget 规则写进真实用户配置。
void EnsureBuiltinRules(TrayNestConfig& cfg, const std::filesystem::path& exeDir) {
  auto hasExe = [&](std::string_view exe) {
    for (const auto& rule : cfg.rules) {
      if (rule.match.exeName == exe) {
        return true;
      }
    }
    return false;
  };

  auto patchTestTarget = [&](AppRule& rule) {
    rule.behavior.interceptMinimize = true;
    rule.behavior.interceptClose = true;
    rule.behavior.interceptAltF4 = true;
    rule.behavior.watchdogRelaunch = true;
    rule.behavior.watchdogDelayMs = 1200;
    rule.behavior.flashOnActivity = true;
    rule.behavior.participateBossKey = true;
    rule.behavior.hideOnStartup = false;
    rule.behavior.startupDelayMs = 1200;
    rule.behavior.muteWhenInTray = false;
    rule.behavior.trayMode = "ProxyPerApp";
    rule.launch.exePath = WideToUtf8((exeDir / "TrayNestTestTarget.exe").wstring());
  };

  for (auto& rule : cfg.rules) {
    if (rule.match.exeName == "TrayNestTestTarget.exe") {
      patchTestTarget(rule);
      return;
    }
  }

  std::error_code ec;
  const bool devEnv = std::filesystem::exists(exeDir / "TrayNestTestTarget.exe", ec);
  if (devEnv && !hasExe("TrayNestTestTarget.exe")) {
    AppRule rule;
    rule.id = "builtin-test-target";
    rule.displayName = "TrayNest Test Target";
    rule.match.exeName = "TrayNestTestTarget.exe";
    patchTestTarget(rule);
    cfg.rules.push_back(std::move(rule));
  }
}

std::string ExeBaseFromHwnd(HWND hwnd) {
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid == 0) {
    return {};
  }
  HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!proc) {
    return {};
  }
  wchar_t path[MAX_PATH]{};
  DWORD size = MAX_PATH;
  std::string out;
  if (QueryFullProcessImageNameW(proc, 0, path, &size)) {
    out = WideToUtf8(std::filesystem::path(path).filename().wstring());
  }
  CloseHandle(proc);
  return out;
}

std::int64_t ProcessCreateTimeUtc(std::uint32_t pid) {
  HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (proc == nullptr) {
    return 0;
  }
  FILETIME created{}, exit{}, kernel{}, user{};
  if (!GetProcessTimes(proc, &created, &exit, &kernel, &user)) {
    CloseHandle(proc);
    return 0;
  }
  CloseHandle(proc);
  ULARGE_INTEGER uli{};
  uli.LowPart = created.dwLowDateTime;
  uli.HighPart = created.dwHighDateTime;
  return static_cast<std::int64_t>(uli.QuadPart);
}

std::string TrimRequest(std::string_view req) {
  std::string s(req);
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) {
    s.pop_back();
  }
  while (!s.empty() && (s.front() == ' ')) {
    s.erase(s.begin());
  }
  return s;
}

}  // namespace

TrayNestDaemon* TrayNestDaemon::instance_ = nullptr;

TrayNestDaemon* TrayNestDaemon::Instance() { return instance_; }

int TrayNestDaemon::Run(int argc, wchar_t** argv) {
  instance_ = this;
  const auto cli = ipc::ParseCli(argc, argv);

  SingleInstanceLock lock;
  if (!lock.Acquire()) {
    std::string response;
    ipc::ParsedCli forward = cli;
    if (cli.command == ipc::CliCommand::None) {
      forward.command = ipc::CliCommand::OpenSettings;
    }
    if (forward.command != ipc::CliCommand::None) {
      if (ipc::SendCommandToRunningInstance(forward, &response)) {
        if (cli.command == ipc::CliCommand::Status) {
          const auto trimmed = TrimRequest(response);
          fwrite(trimmed.c_str(), 1, trimmed.size(), stdout);
          fputc('\n', stdout);
        }
        return response.starts_with("ERR") ? 1 : 0;
      }
      return 2;
    }
    return 0;
  }

  if (cli.command == ipc::CliCommand::Exit) {
    return 0;
  }
  const int rc = StartPrimaryInstance(cli);
  lock.Release();
  return rc;
}

int TrayNestDaemon::StartPrimaryInstance(const ipc::ParsedCli& cli) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

  const auto paths = ResolvePathContext(cli.forcePortable ? ConfigLocationMode::Portable :
                                                             ConfigLocationMode::Auto);
  exeDir_ = paths.exeDir;
  configStore_ = ConfigStore(paths.configFile);
  hiddenStore_ = HiddenStateStore(paths.hiddenStateFile);
  Logger::Instance().SetLogDirectory(paths.logDir);

  const auto loaded = configStore_.Load();
  config_ = loaded.config;
  ui::SetLanguage(config_.global.language);
  settingsWindow_.SyncLanguage(config_.global.language);
  std::error_code sec;
  const bool testTargetAvailable = !InstanceNamespaceSuffix().empty() &&
      std::filesystem::exists(paths.exeDir / "TrayNestTestTarget.exe", sec);
  // 规则卫生:同 id 去重、移除自我吞噬规则(把 TrayNest 自己的窗口收纳了)、
  // E2E 测试残留(m6-hot-reload-probe)与空匹配损坏规则。
  // 旧「每次启动删除 reaper-import」的临时补丁已废除 —— 那会让用户的 REAPER
  // 规则每次重启都悄悄消失。
  bool configMutated = ConfigStore::SanitizeRuntimeRules(config_, testTargetAvailable, true);
  const auto before = config_.rules.size();
  if (testTargetAvailable) {
    EnsureBuiltinRules(config_, paths.exeDir);
  }
  if (config_.rules.size() != before) {
    configMutated = true;
  }
  if (configMutated || loaded.usedBackup) {
    configStore_.Save(config_);
  }
  PublishMatcher();

  WNDCLASSW wc{};
  wc.lpfnWndProc = SinkWndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = SinkClass();
  RegisterClassW(&wc);

  sinkHwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, SinkClass(), L"TrayNest", WS_POPUP, 0, 0, 0, 0,
                              nullptr, nullptr, wc.hInstance, nullptr);
  if (!sinkHwnd_) {
    return 1;
  }
  SetWindowLongPtrW(sinkHwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

  taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
  trayCallbackMessage_ = RegisterWindowMessageW(L"TrayNestShellNotify");

  masterIcon_.reset(static_cast<HICON>(
      LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101), IMAGE_ICON,
                 GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR)));
  if (masterIcon_ == nullptr) {
    masterIcon_.reset(CopyIcon(LoadIconW(nullptr, IDI_APPLICATION)));
  }
  trayManager_.Initialize(sinkHwnd_, masterIcon_.get(), config_.global.clickDebounceMs,
                          config_.global.useStableTrayGuids && InstanceNamespaceSuffix().empty());
  trayManager_.SetMenuHandler([this](traynest::tray::TrayMenuCommand cmd, HWND target) {
    OnMenuCommand(cmd, target);
  });
  settingsWindow_.SetApplyHandler([this]() {
    ReloadConfigFromDisk();
    RefreshSettingsUi();
  });
  settingsWindow_.SetCloseHandler([this]() { TrimCurrentProcessWorkingSet(); });
  settingsWindow_.SetImportAhkHandler([this]() { ImportRuleDialog(); });
  settingsWindow_.SetRefreshAppsHandler([this]() { RefreshSettingsUi(); });
  settingsWindow_.SetProtectSelectedAppHandler(
      [this](int index) { ProtectDiscoverableApp(index); });
  settingsWindow_.SetDisableNestRuleHandler(
      [this](int index) { DisableNestForRule(index); });
  settingsWindow_.SetWindowPickedHandler([this](HWND hwnd) {
    if (hwnd == nullptr) {
      settingsWindow_.SetStatus(Tr(L"已取消选择窗口。", L"Window selection canceled."));
      return;
    }
    const auto facts = CollectFacts(hwnd);
    if (AddOrUpdateFriendlyRule(facts)) {
      settingsWindow_.SetStatus(Tr(L"已为 ", L"Enabled for ") + facts.exeName + Tr(L" 开启收纳。", L"."));
    }
  });
  settingsWindow_.SetRuleSelectionHandler([this](int index) { LoadInspectorForRule(index); });
  settingsWindow_.SetSaveRuleHandler([this]() { SaveSelectedRuleFromInspector(); });
  settingsWindow_.SetDeleteRuleHandler([this]() { DeleteSelectedRuleFromInspector(); });
  settingsWindow_.SetApplyNestPresetHandler([this]() { ApplyNestPresetToSelectedRule(); });
  settingsWindow_.SetLanguageHandler([this](std::string choice) { ChangeLanguage(std::move(choice)); });
  settingsWindow_.SetMinimizeHandler([this]() {
    trayManager_.SetMasterVisible(true);
    if (trayManager_.master_visible() && PersistHiddenState()) {
      return true;
    }
    trayManager_.SetMasterVisible(config_.global.showMasterTrayIcon);
    return false;
  });
  settingsWindow_.SetGlobalToggleHandler([this](traynest::ui::SettingsGlobalToggle which, bool on) {
    const auto previous = config_.global;
    switch (which) {
      case traynest::ui::SettingsGlobalToggle::GlobalRightClickMin:
        config_.global.enableGlobalRightClickMin = on;
        break;
      case traynest::ui::SettingsGlobalToggle::RespectFullscreenDnd:
        config_.global.respectFullscreenDnd = on;
        break;
      case traynest::ui::SettingsGlobalToggle::EnableBossKey:
        config_.global.enableBossKey = on;
        break;
      case traynest::ui::SettingsGlobalToggle::BossKeyMute:
        config_.global.bossKeyMuteAudio = on;
        break;
      case traynest::ui::SettingsGlobalToggle::LaunchAtStartup:
        config_.global.launchAtStartup = on;
        break;
      case traynest::ui::SettingsGlobalToggle::RestoreAllOnExit:
        config_.global.restoreAllOnExit = on;
        break;
      case traynest::ui::SettingsGlobalToggle::RunElevatedTask:
        config_.global.runElevatedTask = on;
        break;
    }
    const bool startupChanged =
        previous.launchAtStartup != config_.global.launchAtStartup ||
        previous.runElevatedTask != config_.global.runElevatedTask;
    if (startupChanged && !SyncLaunchAtStartup(config_.global)) {
      config_.global = previous;
      startupRegistrationOk_ = SyncLaunchAtStartup(previous);
      settingsWindow_.SetStatus(Tr(L"登录启动设置写入失败。管理员模式需先以管理员身份运行 TrayNest。", L"Could not configure startup. Run TrayNest as administrator to set up elevated startup."));
    } else if (!configStore_.Save(config_)) {
      config_.global = previous;
      if (startupChanged) {
        startupRegistrationOk_ = SyncLaunchAtStartup(previous);
      }
      settingsWindow_.SetStatus(Tr(L"无法保存配置，请检查配置目录的写入权限。", L"Could not save settings. Check write access to the configuration folder."));
    } else if (startupChanged) {
      startupRegistrationOk_ = true;
      settingsWindow_.SetStatus(config_.global.launchAtStartup ? Tr(L"已启用登录启动。", L"Startup at sign-in enabled.") : Tr(L"已关闭登录启动。", L"Startup at sign-in disabled."));
    }
    inputHooks_.UpdateConfig(matcher_, config_.global);
    SyncRegisteredHotkeys();
    RefreshSettingsUi();
  });
  settingsWindow_.SetBossKeyRecordedHandler([this](const traynest::ui::RecordedHotkey& hk) {
    config_.global.bossKey.vk = hk.vk;
    config_.global.bossKey.display = WideToUtf8(hk.display);
    config_.global.bossKey.modifiers.clear();
    if (hk.ctrl) {
      config_.global.bossKey.modifiers.push_back("Ctrl");
    }
    if (hk.alt) {
      config_.global.bossKey.modifiers.push_back("Alt");
    }
    if (hk.shift) {
      config_.global.bossKey.modifiers.push_back("Shift");
    }
    if (hk.win) {
      config_.global.bossKey.modifiers.push_back("Win");
    }
    configStore_.Save(config_);
    inputHooks_.UpdateConfig(matcher_, config_.global);
    SyncRegisteredHotkeys();
  });
  trayManager_.SetUnmuteHandler([this](std::uint32_t pid) { audioGuard_.RestoreProcess(pid); });
  trayManager_.SetMasterLeftClickHandler([this]() {
    if (!settingsWindow_.IsInTray() && config_.global.masterLeftClickAction == "QuickSwitcher") {
      OnQuickSwitcher();
    } else {
      ShowSettingsWindow();
    }
  });

  eventWatcher_ = std::make_unique<WinEventWatcher>(
      [this](HWND hwnd, DWORD event) {
        if (event == EVENT_SYSTEM_MINIMIZESTART) {
          OnMinimize(hwnd);
        }
      });
  eventWatcher_->Start();

  probeWorker_.Start();
  inputHooks_.Start(
      sinkHwnd_, matcher_, &probeWorker_, config_.global,
      [this](HWND hwnd, TitlebarHit hit) {
        PostMessageW(sinkHwnd_, WM_TRAYNEST_INTERCEPT, reinterpret_cast<WPARAM>(hwnd),
                     static_cast<LPARAM>(hit));
      },
      [this]() { PostMessageW(sinkHwnd_, WM_TRAYNEST_BOSS, 0, 0); },
      [this](HWND hwnd) {
        PostMessageW(sinkHwnd_, WM_TRAYNEST_ALTF4, reinterpret_cast<WPARAM>(hwnd), 0);
      },
      [this](HWND hwnd) {
        PostMessageW(sinkHwnd_, WM_TRAYNEST_INTERCEPT, reinterpret_cast<WPARAM>(hwnd),
                       static_cast<LPARAM>(TitlebarHit::Minimize));
      });

  ipc::StartPipeServer(sinkHwnd_, [this](std::string_view request) { return HandleIpcCommand(request); });

  shellHookMsg_ = RegisterWindowMessageW(L"SHELLHOOK");
  shellWatcher_.Start(sinkHwnd_, [this](HWND hwnd) { OnShellFlash(hwnd); });
  watchdog_.SetRelaunchHandler(
      [this](const AppRule& rule, const std::wstring& imagePath, std::uint32_t* newPid) {
        return RelaunchWatchedProcess(rule, imagePath, newPid);
      });
  SetTimer(sinkHwnd_, static_cast<UINT>(kWatchdogTimerId), 500, nullptr);
  SetTimer(sinkHwnd_, static_cast<UINT>(kIdleHideTimerId), 30000, nullptr);
  startupRegistrationOk_ = SyncLaunchAtStartup(config_.global);
  {
    std::vector<std::string> ruleIds;
    ruleIds.reserve(config_.rules.size());
    for (const auto& r : config_.rules) {
      if (!r.id.empty()) {
        ruleIds.push_back(r.id);
      }
    }
    trayManager_.PurgeShellSlotsForRules(ruleIds);
  }
  RecoverPersistedHidden();
  PersistHiddenState();
  SyncRegisteredHotkeys();

  // 主控图标显隐必须真正跟随配置(旧代码 false 时图标照样挂着,只改了个诡异 tooltip)。
  trayManager_.SetMasterVisible(config_.global.showMasterTrayIcon || settingsWindow_.IsInTray());

  bool stayRunning = true;
  int result = 0;
  switch (cli.command) {
    case ipc::CliCommand::Silent:
      break;
    case ipc::CliCommand::RestoreAll:
      RestoreAllHidden();
      stayRunning = false;
      break;
    case ipc::CliCommand::Status:
      std::puts(BuildStatusJson().c_str());
      stayRunning = false;
      break;
    case ipc::CliCommand::QuickSwitcher:
      OnQuickSwitcher();
      break;
    case ipc::CliCommand::ImportAhkPreset:
      ShowSettingsWindow();
      settingsWindow_.SetActivePage(1);
      result = ImportRuleFile(std::filesystem::path(Utf8ToWide(cli.importPath))) ? 0 : 1;
      break;
    default:
      ShowSettingsWindow();
      break;
  }

  running_ = stayRunning;
  MSG msg;
  while (running_.load() && GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  Stop();
  CoUninitialize();
  return result;
}

void TrayNestDaemon::Stop() {
  running_ = false;
  if (sinkHwnd_ != nullptr) {
    KillTimer(sinkHwnd_, static_cast<UINT>(kWatchdogTimerId));
    KillTimer(sinkHwnd_, static_cast<UINT>(kIdleHideTimerId));
  }
  // 退出语义修正:所有退出路径(托盘菜单「退出」、--exit、WM_CLOSE)统一尊重
  // restoreAllOnExit,并落盘 hidden_state;旧代码只有 EXIT IPC 会恢复,
  // 托盘退出会把用户所有已收纳窗口永久留在隐藏状态(“窗口失踪”)。
  if (config_.global.restoreAllOnExit) {
    trayManager_.RestoreAll();
  }
  settingsWindow_.Close();
  PersistHiddenState();
  shellWatcher_.Stop();
  ipc::StopPipeServer();
  inputHooks_.Stop();
  probeWorker_.Stop();
  if (eventWatcher_) {
    eventWatcher_->Stop();
  }
  trayManager_.Shutdown();
  if (sinkHwnd_) {
    if (bossHotkeyRegistered_) {
      UnregisterHotKey(sinkHwnd_, kBossHotKeyId);
      bossHotkeyRegistered_ = false;
    }
    if (globalMinHotkeyRegistered_) {
      UnregisterHotKey(sinkHwnd_, kGlobalMinHotKeyId);
      globalMinHotkeyRegistered_ = false;
    }
    DestroyWindow(sinkHwnd_);
    sinkHwnd_ = nullptr;
  }
}

LRESULT CALLBACK TrayNestDaemon::SinkWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  auto* self = reinterpret_cast<TrayNestDaemon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (msg == WM_NCCREATE) {
    return DefWindowProcW(hwnd, msg, wp, lp);
  }
  if (self == nullptr) {
    return DefWindowProcW(hwnd, msg, wp, lp);
  }

  if (msg == self->taskbarCreatedMsg_ || msg == WM_TRAYNEST_SIMULATE_TASKBAR) {
    self->trayManager_.RebuildAllIcons(self->masterIcon_.get());
    self->PersistHiddenState();
    self->RefreshSettingsUi();
    return 0;
  }

  if (msg == self->trayCallbackMessage_) {
    POINT pt{};
    const auto before = self->trayManager_.SnapshotHidden().size();
    self->trayManager_.OnTrayCallback(wp, lp, &pt);
    if (before != self->trayManager_.SnapshotHidden().size()) {
      self->PersistHiddenState();
      self->RefreshSettingsUi();
    }
    return 0;
  }

  if (msg == WM_TRAYNEST_PIPE_IPC) {
    ipc::DispatchPendingPipeRequest();
    return 0;
  }

  if (msg == WM_CLOSE) {
    PostQuitMessage(0);
    return 0;
  }

  if (msg == WM_QUERYENDSESSION) {
    return TRUE;
  }
  if (msg == WM_ENDSESSION && wp != FALSE) {
    // 关机/注销:走正常退出流程(Stop 内恢复窗口+落盘+摘图标),
    // 防止“无图标隐藏僵尸窗口”。
    PostQuitMessage(0);
    return 0;
  }

  if (msg == WM_TRAYNEST_INTERCEPT) {
    self->OnTitlebarIntercept(reinterpret_cast<HWND>(wp), static_cast<TitlebarHit>(lp));
    return 0;
  }
  if (msg == WM_TRAYNEST_BOSS) {
    self->OnBossKey();
    return 0;
  }
  if (msg == WM_HOTKEY && static_cast<int>(wp) == kBossHotKeyId) {
    Logger::Instance().Info("boss WM_HOTKEY received");
    self->OnBossKey();
    return 0;
  }
  if (msg == WM_HOTKEY && static_cast<int>(wp) == kGlobalMinHotKeyId) {
    HWND fg = GetForegroundWindow();
    if (fg != nullptr) {
      PostMessageW(hwnd, WM_TRAYNEST_INTERCEPT, reinterpret_cast<WPARAM>(fg),
                   static_cast<LPARAM>(TitlebarHit::Minimize));
    }
    return 0;
  }
  if (msg == WM_TRAYNEST_ALTF4) {
    self->OnAltF4Intercept(reinterpret_cast<HWND>(wp));
    return 0;
  }

  if (self->shellHookMsg_ != 0 && msg == self->shellHookMsg_) {
    self->shellWatcher_.OnShellHook(wp, reinterpret_cast<HWND>(lp));
    return 0;
  }

  if (msg == WM_TIMER && wp == self->kWatchdogTimerId) {
    self->OnWatchdogTimer();
    return 0;
  }
  if (msg == WM_TIMER && wp == self->kIdleHideTimerId) {
    self->OnIdleTimer();
    return 0;
  }
  if (msg == WM_TIMER) {
    if (self->trayManager_.OnTrayTimer(wp)) {
      return 0;
    }
  }

  return DefWindowProcW(hwnd, msg, wp, lp);
}

WindowFacts TrayNestDaemon::CollectFacts(HWND hwnd) const {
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

void TrayNestDaemon::OnMenuCommand(traynest::tray::TrayMenuCommand cmd, HWND target) {
  switch (cmd) {
    case traynest::tray::TrayMenuCommand::Restore:
      if (target) {
        trayManager_.RestoreWindow(target, true);
        PersistHiddenState();
      }
      break;
    case traynest::tray::TrayMenuCommand::RestoreAll:
      RestoreAllHidden();
      break;
    case traynest::tray::TrayMenuCommand::ExitApp:
      if (target != nullptr) {
        trayManager_.ForceExitTrackedWindow(target);
        PersistHiddenState();
      }
      break;
    case traynest::tray::TrayMenuCommand::ExitDaemon:
      PostQuitMessage(0);
      break;
    case traynest::tray::TrayMenuCommand::QuickSwitch:
      OnQuickSwitcher();
      break;
    case traynest::tray::TrayMenuCommand::OpenSettings:
      ShowSettingsWindow();
      break;
    default:
      break;
  }
}

void TrayNestDaemon::OnTitlebarIntercept(HWND hwnd, TitlebarHit hit) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  const auto facts = CollectFacts(hwnd);
  const auto match = matcher_->Match(facts);
  if (!match) {
    return;
  }
  if (hit == TitlebarHit::Close && match->rule->behavior.interceptClose) {
    HideManagedWindow(hwnd, *match->rule);
  } else if (hit == TitlebarHit::Minimize && match->rule->behavior.interceptMinimize) {
    HideManagedWindow(hwnd, *match->rule);
  }
}

void TrayNestDaemon::OnBossKey() {
  Logger::Instance().Info(std::string("OnBossKey active=") + (bossHideActive_ ? "1" : "0"));
  if (!bossHideActive_) {
    bossHideMutePass_ = config_.global.bossKeyMuteAudio;
    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
          auto* self = reinterpret_cast<TrayNestDaemon*>(lp);
          if (!IsWindowVisible(hwnd)) {
            return TRUE;
          }
          if (!self->ShouldManageHwnd(hwnd)) {
            return TRUE;
          }
          const auto facts = self->CollectFacts(hwnd);
          const auto match = self->matcher_->Match(facts);
          if (match && match->rule->behavior.participateBossKey) {
            self->HideManagedWindow(hwnd, *match->rule);
          }
          return TRUE;
        },
        reinterpret_cast<LPARAM>(this));
    bossHideMutePass_ = false;
    bossHideActive_ = true;
    Logger::Instance().Info(std::string("boss hide pass done, tracked=") +
                            std::to_string(trayManager_.SnapshotHidden().size()));
  } else {
    RestoreAllHidden();
    bossHideActive_ = false;
    Logger::Instance().Info("boss restore pass done");
  }
}

void TrayNestDaemon::OnAltF4Intercept(HWND hwnd) {
  if (!hwnd) {
    return;
  }
  const auto facts = CollectFacts(hwnd);
  const auto match = matcher_->Match(facts);
  if (match &&
      (match->rule->behavior.interceptAltF4 || match->rule->behavior.interceptClose)) {
    HideManagedWindow(hwnd, *match->rule);
  }
}

void TrayNestDaemon::OnMinimize(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }

  WindowClassifier classifier;
  const auto kind = classifier.Classify(hwnd);
  if (kind == WindowKind::SystemShell) {
    return;
  }
  if (kind == WindowKind::Invalid && !IsIconic(hwnd)) {
    return;
  }

  const auto facts = CollectFacts(hwnd);
  const auto match = matcher_->Match(facts);
  if (!match || !match->rule->behavior.interceptMinimize) {
    return;
  }
  if (!ShouldManageHwnd(hwnd)) {
    return;
  }

  HideManagedWindow(hwnd, *match->rule);
}

bool TrayNestDaemon::HideManagedWindow(HWND hwnd, const AppRule& rule) {
  if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) {
    return false;
  }
  if (trayManager_.IsTracked(hwnd)) {
    trayManager_.SyncExternalStates();
    PersistHiddenState();
    if (trayManager_.IsTracked(hwnd)) {
      return false;
    }
  }
  DWORD ownerPid = 0;
  GetWindowThreadProcessId(hwnd, &ownerPid);
  if (ownerPid == GetCurrentProcessId() || hwnd == sinkHwnd_) {
    return false;
  }

  const auto facts = CollectFacts(hwnd);
  // 无标题窗口几乎都是输入法/框架注入的辅助窗口(本机实测搜狗向每个 GUI 进程
  // 注入 class=SoPY_Status、title 为空的可见窗口)。若按 exeName 通配规则把它
  // 一起收进托盘,会出现“多收/漏还”的诡异行为。仅当规则显式指定类名时才允许。
  if (facts.title.empty() && (rule.match.windowClass.empty() || rule.match.windowClass == "*")) {
    return false;
  }
  HiddenEntry entry;
  entry.hwnd = hwnd;
  entry.ruleId = rule.id;
  entry.exeName = WideToUtf8(facts.exeName);
  entry.title = facts.title;
  entry.placement = WindowOps::CapturePlacement(hwnd);
  if (!entry.placement.valid) {
    return false;
  }
  entry.icon = IconExtractor::ExtractWindowIcon(hwnd);
  if (!entry.icon) {
    entry.icon = UniqueIcon(CopyIcon(LoadIconW(nullptr, IDI_APPLICATION)));
  }

  DWORD mutedPid = 0;
  if (rule.behavior.muteWhenInTray ||
      (bossHideMutePass_ && config_.global.bossKeyMuteAudio)) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != 0 && audioGuard_.MuteProcess(pid)) {
      entry.mutedByTray = true;
      mutedPid = pid;
    }
  }
  if (rule.behavior.trimMemoryOnHide) {
    TryTrimProcessWorkingSet(hwnd);
  }

  if (!trayManager_.TrackHiddenWindow(std::move(entry)) ||
      !PersistHiddenState() || !WindowOps::HideWindow(hwnd)) {
    trayManager_.DiscardTracking(hwnd);
    if (mutedPid != 0) {
      audioGuard_.RestoreProcess(mutedPid);
    }
    PersistHiddenState();
    return false;
  }
  RefreshSettingsUi();
  return true;
}

bool TrayNestDaemon::PersistHiddenState() {
  HiddenStateDocument doc;
  doc.version = 1;
  doc.daemonPid = GetCurrentProcessId();
  doc.updatedAtUtc = "live";
  for (const auto& entry : trayManager_.SnapshotHidden()) {
    HiddenWindowRecord rec;
    rec.hwnd = reinterpret_cast<std::uint64_t>(entry.hwnd);
    DWORD pid = 0;
    GetWindowThreadProcessId(entry.hwnd, &pid);
    rec.pid = pid;
    rec.processCreateTimeUtc = ProcessCreateTimeUtc(pid);
    rec.exePath = entry.exeName;
    rec.ruleId = entry.ruleId;
    rec.title = WideToUtf8(entry.title);
    rec.wasMaximized =
        entry.placement.valid && (entry.placement.placement.showCmd == SW_SHOWMAXIMIZED ||
                                  (entry.placement.placement.flags & WPF_RESTORETOMAXIMIZED) != 0);
    rec.mutedByTrayNest = entry.mutedByTray;
    doc.hiddenWindows.push_back(std::move(rec));
  }
  if (settingsWindow_.IsInTray()) {
    HiddenWindowRecord record;
    record.hwnd = reinterpret_cast<std::uint64_t>(settingsWindow_.Handle());
    record.pid = GetCurrentProcessId();
    record.processCreateTimeUtc = ProcessCreateTimeUtc(record.pid);
    record.exePath = "TrayNest.exe";
    record.ruleId = "traynest-settings";
    record.title = "TrayNest";
    record.wasMaximized = settingsWindow_.WasMaximized();
    doc.hiddenWindows.push_back(std::move(record));
  }
  return hiddenStore_.Save(doc);
}

void TrayNestDaemon::RestoreAllHidden() {
  trayManager_.RestoreAll();
  PersistHiddenState();
}

std::string TrayNestDaemon::BuildStatusJson() const {
  json::Object root;
  root.emplace("rules", json::Value(static_cast<int>(config_.rules.size())));
  json::Array ruleExes;
  for (const auto& rule : config_.rules) {
    if (!rule.match.exeName.empty()) {
      ruleExes.push_back(json::Value(rule.match.exeName));
    }
  }
  root.emplace("ruleExes", json::Value(std::move(ruleExes)));
  json::Array hidden;
  for (const auto& entry : trayManager_.SnapshotHidden()) {
    json::Object h;
    h.emplace("exe", json::Value(entry.exeName));
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%p", entry.hwnd);
    h.emplace("hwnd", json::Value(std::string(buf)));
    hidden.push_back(json::Value(std::move(h)));
  }
  root.emplace("hidden", json::Value(std::move(hidden)));
  json::Array flashing;
  for (const auto& exe : trayManager_.SnapshotActivityFlashExes()) {
    flashing.push_back(json::Value(exe));
  }
  root.emplace("flashing", json::Value(std::move(flashing)));
  return json::Serialize(json::Value(std::move(root)), false);
}

void TrayNestDaemon::OnShellFlash(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  const auto facts = CollectFacts(hwnd);
  const auto match = matcher_->Match(facts);
  if (match && match->rule->behavior.flashOnActivity) {
    trayManager_.SetActivityFlash(hwnd, true);
  }
}

void TrayNestDaemon::OnWatchdogTimer() {
  if (matcher_ == nullptr) {
    return;
  }
  // 显示逻辑自愈:窗口被外部恢复或销毁时,同步撤掉对应代理图标,
  // 杜绝「窗口明明开着、托盘还挂着隐藏图标」的假僵尸。
  if (trayManager_.SyncExternalStates() > 0) {
    PersistHiddenState();
    RefreshSettingsUi();
  }
  watchdog_.TrackForegroundTargets(*matcher_);
  watchdog_.Tick(GetTickCount64());
  ScanStartupAutoHide();
}

void TrayNestDaemon::ScanStartupAutoHide() {
  if (matcher_ == nullptr) {
    return;
  }
  EnumWindows(
      [](HWND hwnd, LPARAM lp) -> BOOL {
        auto* self = reinterpret_cast<TrayNestDaemon*>(lp);
        if (!IsWindowVisible(hwnd)) {
          return TRUE;
        }
        if (!self->ShouldManageHwnd(hwnd)) {
          return TRUE;
        }
        const auto facts = self->CollectFacts(hwnd);
        const auto match = self->matcher_->Match(facts);
        if (!match || !match->rule->behavior.hideOnStartup) {
          return TRUE;
        }
        for (const auto& pending : self->startupHidePending_) {
          if (pending.hwnd == hwnd) {
            return TRUE;
          }
        }
        for (const auto& snap : self->trayManager_.SnapshotHidden()) {
          if (snap.hwnd == hwnd) {
            return TRUE;
          }
        }
        const ULONGLONG ready = GetTickCount64() +
                                static_cast<ULONGLONG>(std::max(0, match->rule->behavior.startupDelayMs));
        self->startupHidePending_.push_back(StartupHidePending{hwnd, ready});
        return TRUE;
      },
      reinterpret_cast<LPARAM>(this));

  for (auto it = startupHidePending_.begin(); it != startupHidePending_.end();) {
    if (!IsWindow(it->hwnd)) {
      it = startupHidePending_.erase(it);
      continue;
    }
    if (GetTickCount64() < it->readyAtMs) {
      ++it;
      continue;
    }
    const auto facts = CollectFacts(it->hwnd);
    const auto match = matcher_->Match(facts);
    if (match && IsWindowVisible(it->hwnd)) {
      HideManagedWindow(it->hwnd, *match->rule);
    }
    it = startupHidePending_.erase(it);
  }
}

bool TrayNestDaemon::RelaunchWatchedProcess(const AppRule& rule, const std::wstring& imagePath,
                                             std::uint32_t* newPid) {
  if (newPid == nullptr) {
    return false;
  }
  std::wstring exe =
      rule.launch.exePath.empty() ? imagePath : Utf8ToWide(rule.launch.exePath);
  if (exe.empty()) {
    return false;
  }
  std::wstring cmd = L"\"" + exe + L"\"";
  const std::wstring args = Utf8ToWide(rule.launch.arguments);
  if (!args.empty()) {
    cmd += L" ";
    cmd += args;
  }
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  const BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr,
                                 rule.launch.workingDir.empty()
                                     ? nullptr
                                     : Utf8ToWide(rule.launch.workingDir).c_str(),
                                 &si, &pi);
  if (!ok) {
    return false;
  }
  *newPid = pi.dwProcessId;
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return true;
}

void TrayNestDaemon::RecoverPersistedHidden() {
  const auto doc = hiddenStore_.Load();
  if (!doc) {
    return;
  }
  for (const auto& rec : doc->hiddenWindows) {
    HWND hwnd = reinterpret_cast<HWND>(rec.hwnd);
    if (hwnd == nullptr || !IsWindow(hwnd) || IsWindowVisible(hwnd)) {
      continue;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!HiddenStateStore::ValidateProcessIdentity(rec, pid, ProcessCreateTimeUtc(pid))) {
      continue;
    }
    const auto facts = CollectFacts(hwnd);
    const auto match = matcher_->Match(facts);
    HiddenEntry entry;
    entry.hwnd = hwnd;
    entry.ruleId = match ? match->rule->id : rec.ruleId;
    entry.exeName = rec.exePath.empty() ? WideToUtf8(facts.exeName) : rec.exePath;
    entry.title = facts.title;
    entry.placement = WindowOps::CapturePlacement(hwnd);
    entry.icon = IconExtractor::ExtractWindowIcon(hwnd);
    if (!entry.icon) {
      entry.icon = UniqueIcon(CopyIcon(LoadIconW(nullptr, IDI_APPLICATION)));
    }
    entry.mutedByTray = rec.mutedByTrayNest;
    if (entry.placement.valid && rec.wasMaximized) {
      entry.placement.placement.showCmd = SW_SHOWMAXIMIZED;
    }
    const auto placement = entry.placement;
    if (!match || !trayManager_.RetrackHiddenWindow(std::move(entry))) {
      WindowOps::RestoreWindow(hwnd, placement, false);
      if (rec.mutedByTrayNest) {
        audioGuard_.RestoreProcess(pid);
      }
    }
  }
}

void TrayNestDaemon::ImportRuleDialog() {
  wchar_t fileBuf[32768]{};
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = settingsWindow_.Handle();
  std::wstring filters;
  for (const auto& [label, pattern] :
       {std::pair{Tr(L"可导入的文件", L"Importable files"), L"*.exe;*.ahk"},
        std::pair{Tr(L"应用程序", L"Executables"), L"*.exe"},
        std::pair{Tr(L"AutoHotkey 预设", L"AutoHotkey presets"), L"*.ahk"}}) {
    filters.append(label).push_back(L'\0');
    filters.append(pattern).push_back(L'\0');
  }
  ofn.lpstrFilter = filters.c_str();
  ofn.lpstrFile = fileBuf;
  ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuf));
  ofn.lpstrTitle = Tr(L"选择应用程序或 AutoHotkey 预设", L"Select an executable or an AutoHotkey preset");
  ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&ofn)) {
    if (CommDlgExtendedError() != 0) {
      settingsWindow_.SetStatus(Tr(L"无法打开文件选择器，请重试。", L"Could not open the file picker. Try again."));
    }
    return;
  }
  ImportRuleFile(fileBuf);
}

bool TrayNestDaemon::ImportRuleFile(const std::filesystem::path& path) {
  const auto extension = ToLowerAscii(WideToUtf8(path.extension().native()));
  AppRule rule;
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    settingsWindow_.SetStatus(Tr(L"找不到所选文件，请重新选择。", L"The selected file was not found. Select it again."));
    return false;
  }
  if (extension == ".exe") {
    rule.match.exeName = WideToUtf8(path.filename().native());
    rule.displayName = WideToUtf8(path.stem().native());
    rule.launch.exePath = WideToUtf8(path.native());
    rule.id = "app-" + ToLowerAscii(rule.match.exeName);
  } else if (extension == ".ahk") {
    const auto preset = ConfigStore::ParseAhkPreset(path);
    if (!preset) {
      settingsWindow_.SetStatus(Tr(L"找不到唯一的程序路径。请选择含固定 EXE 路径的 AHK 文件，或直接选择 EXE。", L"No unique executable path found. Choose an AHK file with a fixed path or select the executable directly."));
      return false;
    }
    rule = *preset;
  } else {
    settingsWindow_.SetStatus(Tr(L"请选择 .exe 或 .ahk 文件。", L"Select an .exe or .ahk file."));
    return false;
  }
  const auto exe = ToLowerAscii(rule.match.exeName);
  if (exe == "traynest.exe" || exe == "trayguard.exe") {
    settingsWindow_.SetStatus(Tr(L"请为其他应用创建规则。", L"Select an app other than TrayNest."));
    return false;
  }
  const std::wstring name = Utf8ToWide(rule.displayName);
  auto next = config_;
  const auto existing = std::find_if(next.rules.begin(), next.rules.end(), [&](const AppRule& old) {
    return old.id == rule.id ||
           (ToLowerAscii(old.match.exeName) == exe && !old.match.matchByFullPath &&
            old.match.windowClass == rule.match.windowClass && old.match.titlePattern == "*");
  });
  const int index = static_cast<int>(existing - next.rules.begin());
  if (existing == next.rules.end()) {
    next.rules.push_back(std::move(rule));
  } else {
    // Re-import refreshes launch details without discarding edited behavior or rule identity.
    existing->launch = std::move(rule.launch);
    existing->enabled = true;
  }
  if (!CommitRules(std::move(next))) {
    return false;
  }
  settingsWindow_.FocusRuleIndex(index);
  settingsWindow_.SetStatus(Tr(L"已导入 ", L"Imported ") + name + Tr(L"。可在右侧调整收纳行为。", L". Edit its tray behavior in the details panel."));
  return true;
}

bool TrayNestDaemon::CommitRules(TrayNestConfig next) {
  if (!configStore_.Save(next)) {
    settingsWindow_.SetStatus(Tr(L"无法保存规则，请检查配置目录的写入权限。", L"Could not save the rule. Check write access to the configuration folder."));
    return false;
  }
  config_ = std::move(next);
  PublishMatcher();
  RestoreUnmanagedWindows();
  RefreshSettingsUi();
  return true;
}

void TrayNestDaemon::LoadInspectorForRule(int index) {
  if (index < 0 || index >= static_cast<int>(config_.rules.size())) {
    return;
  }
  const auto& r = config_.rules[static_cast<std::size_t>(index)];
  traynest::ui::RuleInspectorModel model;
  model.displayName = Utf8ToWide(r.displayName);
  model.exeName = Utf8ToWide(r.match.exeName);
  model.windowClass = Utf8ToWide(r.match.windowClass);
  model.titlePattern =
      Utf8ToWide(r.match.titlePattern.empty() ? "*" : r.match.titlePattern);
  model.enabled = r.enabled;
  model.interceptMinimize = r.behavior.interceptMinimize;
  model.interceptClose = r.behavior.interceptClose;
  model.watchdogRelaunch = r.behavior.watchdogRelaunch;
  model.muteWhenInTray = r.behavior.muteWhenInTray;
  settingsWindow_.LoadRuleInspector(model);
}

void TrayNestDaemon::SaveSelectedRuleFromInspector() {
  const bool creating = settingsWindow_.IsDraftRule();
  int index = settingsWindow_.GetSelectedRuleIndex();
  if (!creating && (index < 0 || index >= static_cast<int>(config_.rules.size()))) {
    return;
  }
  traynest::ui::RuleInspectorModel model;
  if (!settingsWindow_.ReadRuleInspector(model)) {
    return;
  }
  const auto start = model.exeName.find_first_not_of(L" \t");
  std::wstring exe = start == std::wstring::npos ? L"" :
      model.exeName.substr(start, model.exeName.find_last_not_of(L" \t") - start + 1);
  if ((!exe.empty() || creating) &&
      (exe.empty() || exe.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos ||
       !ToLowerAscii(WideToUtf8(exe)).ends_with(".exe") || exe.size() <= 4)) {
    settingsWindow_.SetStatus(Tr(L"请输入进程文件名，例如 notepad.exe。", L"Enter a process filename such as notepad.exe."));
    return;
  }
  const auto exeName = WideToUtf8(exe);
  const auto exeKey = ToLowerAscii(exeName);
  if (exeKey == "traynest.exe" || exeKey == "trayguard.exe" ||
      model.windowClass == L"TrayNestSettingsWindow" ||
      (exe.empty() && (model.windowClass.empty() || model.windowClass == L"*") &&
       config_.rules[index].match.exeFullPath.empty())) {
    settingsWindow_.SetStatus(Tr(L"请选择有效的应用进程或窗口类名。", L"Enter a valid process name or window class."));
    return;
  }
  auto next = config_;
  if (creating) {
    auto sameMatch = [&](const AppRule& rule) {
      return ToLowerAscii(rule.match.exeName) == exeKey && !rule.match.matchByFullPath &&
             rule.match.windowClass == WideToUtf8(model.windowClass) &&
             rule.match.titlePattern == WideToUtf8(model.titlePattern);
    };
    if (std::any_of(next.rules.begin(), next.rules.end(), sameMatch)) {
      settingsWindow_.SetStatus(Tr(L"已存在相同匹配条件的规则，请在左侧选择它进行编辑。", L"A rule with these criteria already exists. Select it to edit it."));
      return;
    }
    index = static_cast<int>(next.rules.size());
    AppRule newRule;
    const std::string baseId = "user-" + exeKey;
    newRule.id = baseId;
    for (int suffix = 2; std::any_of(next.rules.begin(), next.rules.end(), [&](const AppRule& old) {
           return old.id == newRule.id;
         }); ++suffix) {
      newRule.id = baseId + "-" + std::to_string(suffix);
    }
    next.rules.push_back(std::move(newRule));
  }
  auto& rule = next.rules[index];
  rule.displayName = model.displayName.empty() ? exeName : WideToUtf8(model.displayName);
  rule.match.exeName = exeName;
  rule.match.windowClass = WideToUtf8(model.windowClass);
  rule.match.titlePattern = WideToUtf8(model.titlePattern);
  rule.enabled = model.enabled;
  rule.behavior.interceptMinimize = model.interceptMinimize;
  rule.behavior.interceptClose = model.interceptClose;
  rule.behavior.watchdogRelaunch = model.watchdogRelaunch;
  rule.behavior.muteWhenInTray = model.muteWhenInTray;
  if (CommitRules(std::move(next))) {
    settingsWindow_.FocusRuleIndex(index);
    settingsWindow_.SetStatus(creating ? Tr(L"规则已创建并保存。", L"Rule created and saved.") : Tr(L"规则已保存。", L"Rule saved."));
  }
}

void TrayNestDaemon::DeleteSelectedRuleFromInspector() {
  const int index = settingsWindow_.GetSelectedRuleIndex();
  if (index < 0 || index >= static_cast<int>(config_.rules.size())) {
    return;
  }
  auto next = config_;
  next.rules.erase(next.rules.begin() + index);
  if (CommitRules(std::move(next))) {
    settingsWindow_.SetStatus(Tr(L"规则已删除。已收纳的关联窗口会恢复。", L"Rule deleted. Associated windows will be restored."));
  }
}

void TrayNestDaemon::DisableNestForRule(int ruleIndex) {
  if (ruleIndex < 0 || ruleIndex >= static_cast<int>(config_.rules.size())) {
    return;
  }
  auto next = config_;
  auto& rule = next.rules[ruleIndex];
  rule.enabled = false;
  const std::wstring label = Utf8ToWide(rule.displayName.empty() ? rule.match.exeName : rule.displayName);
  if (CommitRules(std::move(next))) {
    settingsWindow_.SetStatus(Tr(L"已关闭 ", L"Disabled for ") + label + Tr(L" 的收纳。", L"."));
  }
}

void TrayNestDaemon::ApplyNestPresetToSelectedRule() {
  const int index = settingsWindow_.GetSelectedRuleIndex();
  if (index < 0 || index >= static_cast<int>(config_.rules.size())) {
    return;
  }
  auto next = config_;
  ApplyOneClickNestPreset(next.rules[index]);
  if (CommitRules(std::move(next))) {
    settingsWindow_.SetStatus(Tr(L"已套用最小化和关闭时收纳的设置。", L"Applied the preset for minimize and close."));
  }
}

void TrayNestDaemon::RefreshDiscoverableApps() {
  discoverableApps_.clear();
  struct Scan {
    TrayNestDaemon* self = nullptr;
    std::unordered_set<std::wstring> seenExe;
  };
  Scan scan{this};
  EnumWindows(
      [](HWND hwnd, LPARAM lp) -> BOOL {
        auto* scanCtx = reinterpret_cast<Scan*>(lp);
        auto* self = scanCtx->self;
        if (!IsWindowVisible(hwnd) || !self->ShouldManageHwnd(hwnd)) {
          return TRUE;
        }
        WindowClassifier classifier;
        if (classifier.Classify(hwnd) == WindowKind::SystemShell) {
          return TRUE;
        }
        const auto facts = self->CollectFacts(hwnd);
        if (facts.exeName.empty() || facts.title.empty()) {
          return TRUE;
        }
        if (_wcsicmp(facts.exeName.c_str(), L"TrayNest.exe") == 0) {
          return TRUE;
        }
        const std::wstring key = facts.exeName;
        if (self->matcher_) {
          const auto matched = self->matcher_->Match(facts);
          if (matched && matched->rule->enabled) {
            return TRUE;
          }
        }
        if (scanCtx->seenExe.count(key) != 0) {
          return TRUE;
        }
        scanCtx->seenExe.insert(key);
        self->discoverableApps_.push_back(facts);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&scan));
}

bool TrayNestDaemon::AddOrUpdateFriendlyRule(const WindowFacts& facts) {
  const auto exe = WideToUtf8(facts.exeName);
  const auto exeKey = ToLowerAscii(exe);
  if (exe.empty() || exeKey == "traynest.exe" || exeKey == "trayguard.exe") {
    settingsWindow_.SetStatus(Tr(L"无法识别应用进程，请重新选取窗口或手动填写进程名。", L"Could not identify the process. Pick the window again or enter the process name."));
    return false;
  }
  const auto cls = WideToUtf8(facts.windowClass);
  auto next = config_;
  auto matching = [&](const AppRule& rule) {
    return ToLowerAscii(rule.match.exeName) == exeKey && !rule.match.matchByFullPath &&
           (rule.match.windowClass.empty() || rule.match.windowClass == cls) &&
           rule.match.titlePattern == "*";
  };
  const auto existing = std::find_if(next.rules.begin(), next.rules.end(), matching);
  const int index = static_cast<int>(existing - next.rules.begin());
  if (existing == next.rules.end()) {
    AppRule rule;
    const std::string baseId = "app-" + exeKey;
    rule.id = baseId;
    for (int suffix = 2; std::any_of(next.rules.begin(), next.rules.end(), [&](const AppRule& old) {
           return old.id == rule.id;
         }); ++suffix) {
      rule.id = baseId + "-" + std::to_string(suffix);
    }
    rule.displayName = exe;
    rule.match.exeName = exe;
    rule.match.windowClass = cls;
    ApplyOneClickNestPreset(rule);
    next.rules.push_back(std::move(rule));
  } else {
    ApplyOneClickNestPreset(*existing);
  }
  if (!CommitRules(std::move(next))) {
    return false;
  }
  settingsWindow_.FocusRuleIndex(index);
  return true;
}

void TrayNestDaemon::ProtectDiscoverableApp(int index) {
  if (index < 0 || index >= static_cast<int>(discoverableApps_.size())) {
    return;
  }
  // Refreshing the settings replaces the discovery list.
  const auto facts = discoverableApps_[index];
  if (AddOrUpdateFriendlyRule(facts)) {
    settingsWindow_.SetStatus(Tr(L"已为 ", L"Enabled for ") + facts.exeName + Tr(L" 开启收纳。", L"."));
  }
}

void TrayNestDaemon::ChangeLanguage(std::string choice) {
  auto next = config_;
  next.global.language = std::move(choice);
  if (!configStore_.Save(next)) {
    settingsWindow_.SetStatus(Tr(L"无法保存配置，请检查配置目录的写入权限。", L"Could not save settings. Check write access to the configuration folder."));
    return;
  }
  config_.global.language = std::move(next.global.language);
  ui::SetLanguage(config_.global.language);
  settingsWindow_.SyncLanguage(config_.global.language);
  trayManager_.RefreshTooltips();
  RefreshSettingsUi();
}

void TrayNestDaemon::ReloadConfigFromDisk() {
  const auto previous = config_.global;
  const auto loaded = configStore_.Load();
  config_ = loaded.config;
  ui::SetLanguage(config_.global.language);
  settingsWindow_.SyncLanguage(config_.global.language);
  std::error_code ec;
  const bool testTargetAvailable = !InstanceNamespaceSuffix().empty() &&
      std::filesystem::exists(exeDir_ / "TrayNestTestTarget.exe", ec);
  const bool sanitized = ConfigStore::SanitizeRuntimeRules(config_, testTargetAvailable, false);
  const auto before = config_.rules.size();
  if (testTargetAvailable) {
    EnsureBuiltinRules(config_, exeDir_);
  }
  if (sanitized || config_.rules.size() != before) {
    configStore_.Save(config_);
  }
  PublishMatcher();
  SyncRegisteredHotkeys();
  if (previous.launchAtStartup != config_.global.launchAtStartup ||
      previous.runElevatedTask != config_.global.runElevatedTask) {
    startupRegistrationOk_ = SyncLaunchAtStartup(config_.global);
  }
  trayManager_.SetMasterVisible(config_.global.showMasterTrayIcon || settingsWindow_.IsInTray());
  trayManager_.RefreshTooltips();
  RestoreUnmanagedWindows();
}

void TrayNestDaemon::PublishMatcher() {
  matcher_ = std::make_shared<const RuleMatcher>(config_);
  inputHooks_.UpdateConfig(matcher_, config_.global);
}

void TrayNestDaemon::RestoreUnmanagedWindows() {
  bool restored = false;
  for (const auto& snap : trayManager_.SnapshotHidden()) {
    bool keep = false;
    for (const auto& rule : config_.rules) {
      if (rule.id == snap.ruleId && rule.enabled) {
        keep = true;
        break;
      }
    }
    if (!keep) {
      restored |= trayManager_.RestoreWindow(snap.hwnd, false);
    }
  }
  if (restored) {
    PersistHiddenState();
  }
}

void TrayNestDaemon::SyncRegisteredHotkeys() {
  if (sinkHwnd_ == nullptr) {
    return;
  }
  if (bossHotkeyRegistered_) {
    UnregisterHotKey(sinkHwnd_, kBossHotKeyId);
    bossHotkeyRegistered_ = false;
  }
  if (globalMinHotkeyRegistered_) {
    UnregisterHotKey(sinkHwnd_, kGlobalMinHotKeyId);
    globalMinHotkeyRegistered_ = false;
  }
  inputHooks_.SetBossHandledByRegisterHotKey(false);
  inputHooks_.SetGlobalMinHandledByRegisterHotKey(false);

  if (config_.global.enableBossKey && BossKeyUsableWithRegisterHotKey(config_.global.bossKey)) {
    const UINT mod = BossKeyModifiersToModFlags(config_.global.bossKey);
    const UINT vk = BossKeyVirtualKey(config_.global.bossKey);
    if (RegisterHotKey(sinkHwnd_, kBossHotKeyId, mod, vk)) {
      bossHotkeyRegistered_ = true;
      inputHooks_.SetBossHandledByRegisterHotKey(true);
    }
  }

  if (config_.global.enableGlobalHotkey) {
    const HotkeySpec empty{};
    const UINT mod = BossKeyModifiersToModFlags(empty);
    const UINT vk = static_cast<UINT>('M');
    if (RegisterHotKey(sinkHwnd_, kGlobalMinHotKeyId, mod, vk)) {
      globalMinHotkeyRegistered_ = true;
      inputHooks_.SetGlobalMinHandledByRegisterHotKey(true);
    }
  }
}

bool TrayNestDaemon::SyncLaunchAtStartup(const GlobalConfig& global) {
  if (!InstanceNamespaceSuffix().empty()) {
    return true;
  }
  std::wstring path(32768, L'\0');
  const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (n == 0 || n >= path.size()) {
    return false;
  }
  path.resize(n);
  const bool elevated = global.launchAtStartup && global.runElevatedTask;
  const bool taskOk = traynest::SyncElevatedStartupTask(elevated, path);
  const bool runOk = traynest::SetLaunchAtStartup(global.launchAtStartup && (!elevated || !taskOk), path);
  return taskOk && runOk;
}

void TrayNestDaemon::RefreshSettingsUi() {
  if (!settingsWindow_.IsOpen()) {
    return;
  }
  RefreshDiscoverableApps();
  const auto onoff = [](bool v) -> std::wstring { return v ? Tr(L"开启", L"On") : Tr(L"关闭", L"Off"); };
  std::vector<traynest::ui::OverviewAppCard> cards;
  for (int i = 0; i < static_cast<int>(config_.rules.size()); ++i) {
    const auto& r = config_.rules[static_cast<std::size_t>(i)];
    if (!r.enabled || r.id == "builtin-test-target") {
      continue;
    }
    traynest::ui::OverviewAppCard card;
    card.kind = traynest::ui::OverviewCardKind::DisableNest;
    card.ruleIndex = i;
    card.title = Utf8ToWide(r.displayName.empty() ? r.match.exeName : r.displayName);
    card.subtitle = Tr(L"已开启收纳", L"Tray enabled");
    cards.push_back(std::move(card));
  }
  int discoverIdx = 0;
  for (const auto& app : discoverableApps_) {
    traynest::ui::OverviewAppCard card;
    card.kind = traynest::ui::OverviewCardKind::EnableNest;
    card.title = app.exeName;
    card.subtitle = app.title.empty() ? Tr(L"尚未开启", L"Tray disabled") : app.title;
    card.discoverableIndex = discoverIdx++;
    cards.push_back(std::move(card));
  }
  settingsWindow_.SetOverviewAppCards(std::move(cards));
  std::vector<std::wstring> running;
  struct RunningScan {
    TrayNestDaemon* self = nullptr;
    std::vector<std::wstring>* lines = nullptr;
  };
  if (matcher_ != nullptr) {
    RunningScan scan{this, &running};
    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
          auto* scanCtx = reinterpret_cast<RunningScan*>(lp);
          auto* self = scanCtx->self;
          if (!IsWindowVisible(hwnd) || !self->ShouldManageHwnd(hwnd)) {
            return TRUE;
          }
          WindowClassifier classifier;
          if (classifier.Classify(hwnd) == WindowKind::SystemShell) {
            return TRUE;
          }
          const auto facts = self->CollectFacts(hwnd);
          const auto match = self->matcher_->Match(facts);
          if (!match) {
            return TRUE;
          }
          scanCtx->lines->push_back(facts.exeName + L" — " + facts.title);
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&scan));
  }
  std::wstring runningLine;
  if (!running.empty()) {
    runningLine = Tr(L"前台使用中：", L"Visible managed windows: ") + std::to_wstring(running.size()) + Tr(L" 个已开启收纳的应用", L"");
  }
  const auto hidden = trayManager_.SnapshotHidden();
  std::wstring hiddenLine;
  if (!hidden.empty()) {
    hiddenLine = Tr(L"托盘里：", L"In tray: ") + std::to_wstring(hidden.size()) + Tr(L" 个窗口（点托盘图标可恢复）", L"");
  }
  settingsWindow_.SetOverviewFootnote(std::move(runningLine), std::move(hiddenLine));
  std::vector<std::wstring> rules;
  for (const auto& rule : config_.rules) {
    const std::wstring label = rule.displayName.empty() ? Utf8ToWide(rule.match.exeName)
                                                        : Utf8ToWide(rule.displayName);
    std::wstring exe = Utf8ToWide(rule.match.exeName);
    std::wstring line = label == exe || exe.empty() ? label : label + L"  ·  " + exe;
    if (!rule.enabled) {
      line += Tr(L"  ·  已停用", L"  ·  Disabled");
    }
    rules.push_back(std::move(line));
  }
  settingsWindow_.SetRuleItems(rules);

  const auto& g = config_.global;
  settingsWindow_.SetHotkeyPanelItems({
      Tr(L"主托盘图标左键：", L"Main tray icon click: ") + std::wstring(g.masterLeftClickAction == "QuickSwitcher"
                                         ? Tr(L"打开快捷切换", L"Quick restore") : Tr(L"打开设置", L"Open settings")),
      Tr(L"Ctrl+Alt+M 收纳前台应用：", L"Ctrl+Alt+M sends the active app to tray: ") + onoff(g.enableGlobalHotkey),
      Tr(L"按住 Shift 再点击关闭可直接退出：", L"Shift+click Close to quit the app: ") + onoff(g.shiftBypassModifier),
  });
  settingsWindow_.SetBossKeyDisplay(
      Utf8ToWide(g.bossKey.display.empty() ? "Ctrl+Alt+Z" : g.bossKey.display));

  settingsWindow_.SetOptimizationPanelItems({
      Tr(L"虚拟桌面范围：", L"Virtual desktop scope: ") + std::wstring(g.virtualDesktopMode == "AllDesktops"
                                         ? Tr(L"全部虚拟桌面", L"All desktops") : Tr(L"当前虚拟桌面", L"Current desktop")),
      Tr(L"包含工具窗口：", L"Include tool windows: ") + onoff(g.includeToolWindows),
      Tr(L"显示主托盘图标：", L"Show main tray icon: ") + onoff(g.showMasterTrayIcon),
  });

  std::vector<std::wstring> startupInfo{
      Tr(L"登录启动：", L"Start at sign-in: ") + std::wstring(startupRegistrationOk_ ? (g.launchAtStartup ? Tr(L"已启用", L"Enabled") : Tr(L"已关闭", L"Disabled"))
                                                         : Tr(L"注册失败，请检查启动设置", L"Registration failed. Check startup settings.")),
      Tr(L"配置文件：", L"Settings file: ") + configStore_.Path().native(),
      Tr(L"崩溃恢复记录：", L"Recovery file: ") + configStore_.Path().parent_path().native() + L"\\hidden_state.json",
  };
  settingsWindow_.SetSecurityPanelItems(std::move(startupInfo));
  settingsWindow_.SyncGlobalToggles(g.enableGlobalRightClickMin, g.respectFullscreenDnd, g.enableBossKey,
                                    g.bossKeyMuteAudio, g.launchAtStartup, g.restoreAllOnExit,
                                    g.runElevatedTask);
  if (!settingsWindow_.IsDraftRule() && !config_.rules.empty()) {
    int idx = settingsWindow_.GetSelectedRuleIndex();
    if (idx < 0 || idx >= static_cast<int>(config_.rules.size())) {
      idx = 0;
    }
    settingsWindow_.FocusRuleIndex(idx);
  }
}

bool TrayNestDaemon::ShouldManageHwnd(HWND hwnd) const {
  if (hwnd == nullptr || hwnd == sinkHwnd_) {
    return false;
  }
  // 永不自噬:TrayNest 自己的窗口(设置中心/快捷面板/准星层)一律不收纳。
  // 历史事故:「保护当前窗口」在设置窗口聚焦时点下,生成了 app-TrayNest.exe
  // 规则,设置窗口被吞进托盘后无法再打开,表现为“托盘点了没反应”。
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid == GetCurrentProcessId()) {
    return false;
  }
  return ShouldManageWindowOnDesktop(hwnd, config_.global.virtualDesktopMode);
}

void TrayNestDaemon::ShowSettingsWindow() {
  const bool wasInTray = settingsWindow_.IsInTray();
  settingsWindow_.Show(nullptr);
  if (wasInTray && !settingsWindow_.IsInTray()) {
    trayManager_.SetMasterVisible(config_.global.showMasterTrayIcon);
    PersistHiddenState();
  }
  RefreshSettingsUi();
}

void TrayNestDaemon::OnIdleTimer() {
  LASTINPUTINFO lii{sizeof(lii)};
  if (!GetLastInputInfo(&lii)) {
    return;
  }
  const DWORD idleMs = GetTickCount() - lii.dwTime;
  HWND fg = GetForegroundWindow();
  if (fg == nullptr || fg == sinkHwnd_ || !IsWindowVisible(fg)) {
    return;
  }
  if (!ShouldManageHwnd(fg)) {
    return;
  }
  const auto facts = CollectFacts(fg);
  const auto match = matcher_->Match(facts);
  if (!match) {
    return;
  }
  const int minutes = match->rule->behavior.autoHideIdleMinutes;
  if (minutes <= 0) {
    return;
  }
  if (idleMs < static_cast<DWORD>(minutes) * 60U * 1000U) {
    return;
  }
  HideManagedWindow(fg, *match->rule);
}

void TrayNestDaemon::OnQuickSwitcher() {
  POINT pt{};
  GetCursorPos(&pt);
  std::vector<traynest::ui::QuickSwitcherEntry> entries;
  for (const auto& snap : trayManager_.SnapshotHidden()) {
    traynest::ui::QuickSwitcherEntry item;
    item.hwnd = snap.hwnd;
    item.exeName = snap.exeName;
    item.title = snap.title;
    entries.push_back(std::move(item));
  }
  quickSwitcher_.Show(
      sinkHwnd_, pt, std::move(entries),
      [this](HWND hwnd) {
        if (trayManager_.RestoreWindow(hwnd, true)) {
          PersistHiddenState();
        }
      });
}

std::string TrayNestDaemon::HandleIpcCommand(std::string_view request) {
  const std::string cmd = TrimRequest(request);
  if (cmd == "SILENT") {
    return "OK";
  }
  if (cmd == "OPEN_SETTINGS") {
    ShowSettingsWindow();
    return "OK";
  }
  if (cmd == "QUICK") {
    OnQuickSwitcher();
    return "OK";
  }
  if (cmd == "TRIM_SELF") {
    TrimCurrentProcessWorkingSet();
    return "OK";
  }
  if (cmd == "RELOAD_CONFIG") {
    ReloadConfigFromDisk();
    return "OK";
  }
  if (cmd.starts_with("IMPORT_FILE ")) {
    return ImportRuleFile(std::filesystem::path(Utf8ToWide(cmd.substr(12)))) ? "OK" : "ERR import";
  }
  if (cmd == "STATUS") {
    return BuildStatusJson();
  }
  if (cmd == "RESTORE_ALL") {
    RestoreAllHidden();
    return "OK";
  }
  if (cmd == "EXIT") {
    RestoreAllHidden();
    return "OK";
  }
  if (cmd == "ENABLE_TEST_STARTUP_HIDE") {
    for (auto& rule : config_.rules) {
      if (rule.match.exeName == "TrayNestTestTarget.exe") {
        rule.behavior.hideOnStartup = true;
        rule.behavior.startupDelayMs = 500;
      }
    }
    PublishMatcher();
    return "OK";
  }
  if (cmd == "SIMULATE_TASKBAR_CREATED") {
    PostMessageW(sinkHwnd_, WM_TRAYNEST_SIMULATE_TASKBAR, 0, 0);
    return "OK";
  }
  if (cmd == "METRICS_MOUSE_US") {
    return std::to_string(InputHooks::LastMouseCallbackMicros());
  }
  if (cmd == "METRICS_PROBE_HOOK") {
    InputHooks::RecordSelfTestTimingSample();
    return std::to_string(InputHooks::LastMouseCallbackMicros());
  }
  if (cmd == "SIMULATE_FLASH") {
    HWND hwnd = FindWindowW(L"TrayNestTestTargetClass", L"TrayNest Test Target");
    if (hwnd != nullptr) {
      OnShellFlash(hwnd);
    }
    return "OK";
  }
  if (cmd == "FORCE_EXIT_TARGET") {
    HWND hwnd = FindWindowW(L"TrayNestTestTargetClass", L"TrayNest Test Target");
    if (hwnd != nullptr) {
      trayManager_.ForceExitTrackedWindow(hwnd);
      PersistHiddenState();
      return "OK";
    }
    return "ERR no target";
  }
  if (cmd == "SIMULATE_CLOSE") {
    HWND hwnd = FindWindowW(L"TrayNestTestTargetClass", L"TrayNest Test Target");
    if (hwnd != nullptr) {
      OnTitlebarIntercept(hwnd, TitlebarHit::Close);
      return "OK";
    }
    return "ERR no target";
  }
  if (cmd.rfind("TOGGLE ", 0) == 0) {
    const std::string target = cmd.substr(7);
    const std::wstring wide = Utf8ToWide(target);
    if (trayManager_.ToggleByExeName(wide)) {
      PersistHiddenState();
      return "OK";
    }
    const HWND hwnd = trayManager_.FindVisibleWindowByExe(wide);
    if (hwnd != nullptr) {
      const auto facts = CollectFacts(hwnd);
      const auto match = matcher_->Match(facts);
      if (match) {
        HideManagedWindow(hwnd, *match->rule);
        return "OK";
      }
    }
    return "ERR not found";
  }
  return "ERR unknown";
}

}  // namespace traynest

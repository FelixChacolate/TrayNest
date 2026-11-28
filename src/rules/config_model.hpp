#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace traynest {

struct HotkeySpec {
  std::vector<std::string> modifiers;
  int vk = 0;
  std::string display;
};

struct GlobalConfig {
  std::string language = "auto";
  std::string theme = "light";
  bool launchAtStartup = false;
  bool runElevatedTask = false;
  bool showMasterTrayIcon = true;
  std::string masterLeftClickAction = "OpenSettings";
  std::string defaultClickBehavior = "SingleClickToggle";
  int clickDebounceMs = 350;
  bool enableGlobalRightClickMin = true;
  bool enableGlobalHotkey = true;
  HotkeySpec globalMinimizeHotkey;
  bool enableBossKey = true;
  HotkeySpec bossKey;
  bool bossKeyMuteAudio = true;
  bool shiftBypassModifier = true;
  bool restoreAllOnExit = true;
  std::string crashRecoveryPolicy = "ReattachTray";
  bool respectFullscreenDnd = true;
  bool useStableTrayGuids = true;
  std::string virtualDesktopMode = "CurrentDesktopOnly";
  bool includeToolWindows = false;
};

struct RuleMatch {
  std::string exeName;
  std::string exeFullPath;
  bool matchByFullPath = false;
  std::string windowClass;
  std::string titlePattern = "*";
  std::string excludeTitlePattern;
};

struct RuleLaunch {
  std::string exePath;
  std::string arguments;
  std::string workingDir;
};

struct RuleBehavior {
  std::string trayMode = "ProxyPerApp";
  std::string proxyVisibility = "OnlyWhenMinimized";
  std::string leftClickAction = "InheritGlobal";
  bool interceptMinimize = true;
  bool interceptClose = false;
  bool interceptAltF4 = false;
  bool useUiaButtonDetection = true;
  bool hideOnStartup = false;
  int startupDelayMs = 1200;
  int autoHideIdleMinutes = 0;
  bool hideOwnedPopups = true;
  std::string windowGrouping = "GroupByApp";
  bool participateBossKey = true;
  bool muteWhenInTray = false;
  bool flashOnActivity = true;
  bool watchdogRelaunch = false;
  int watchdogDelayMs = 2000;
  bool watchdogHideAfterRelaunch = false;
  bool trimMemoryOnHide = false;
  bool alwaysOnTopWhenShown = false;
};

struct AppRule {
  std::string id;
  std::string displayName;
  bool enabled = true;
  std::string trayGuid;
  RuleMatch match;
  RuleLaunch launch;
  RuleBehavior behavior;
};

struct TrayNestConfig {
  int schemaVersion = 1;
  GlobalConfig global;
  std::vector<AppRule> rules;
};

// 傻瓜「点一下收纳」时写入的整套默认行为（最小化/关×进托盘、独立图标等）。
inline void ApplyOneClickNestPreset(AppRule& rule) {
  if (rule.trayGuid.empty() && !rule.id.empty()) {
    rule.trayGuid = "rule-slot:" + rule.id;
  }
  rule.enabled = true;
  rule.behavior.trayMode = "ProxyPerApp";
  rule.behavior.proxyVisibility = "OnlyWhenMinimized";
  rule.behavior.leftClickAction = "InheritGlobal";
  rule.behavior.interceptMinimize = true;
  rule.behavior.interceptClose = true;
  rule.behavior.interceptAltF4 = true;
  rule.behavior.useUiaButtonDetection = true;
  rule.behavior.hideOwnedPopups = true;
  rule.behavior.windowGrouping = "GroupByApp";
  rule.behavior.participateBossKey = true;
  rule.behavior.flashOnActivity = true;
}

}  // namespace traynest
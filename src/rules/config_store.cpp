#include "rules/config_store.hpp"

#include "core/json.hpp"
#include "core/paths.hpp"
#include "core/strings.hpp"

#include <cctype>
#include <fstream>
#include <regex>
#include <sstream>
#include <unordered_set>

namespace traynest {
namespace {

std::string ReadFileUtf8(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return {};
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

bool JsonGetBool(const json::Object& obj, const char* key, bool def) {
  const auto it = obj.find(key);
  if (it == obj.end()) {
    return def;
  }
  if (it->second.GetType() == json::Value::Type::Bool) {
    return it->second.AsBool();
  }
  return def;
}

std::string JsonGetString(const json::Object& obj, const char* key,
                          const std::string& def = {}) {
  const auto it = obj.find(key);
  if (it == obj.end()) {
    return def;
  }
  if (it->second.GetType() == json::Value::Type::String) {
    return it->second.AsString();
  }
  return def;
}

int JsonGetInt(const json::Object& obj, const char* key, int def) {
  const auto it = obj.find(key);
  if (it == obj.end()) {
    return def;
  }
  if (it->second.GetType() == json::Value::Type::Number) {
    return static_cast<int>(it->second.AsNumber());
  }
  return def;
}

HotkeySpec ParseHotkey(const json::Object& obj) {
  HotkeySpec spec;
  spec.vk = JsonGetInt(obj, "vk", 0);
  spec.display = JsonGetString(obj, "display");
  if (auto it = obj.find("modifiers"); it != obj.end()) {
    for (const auto& value : it->second.AsArray()) {
      spec.modifiers.push_back(value.AsString());
    }
  }
  return spec;
}

json::Value SerializeHotkey(const HotkeySpec& spec) {
  json::Array modifiers;
  for (const auto& modifier : spec.modifiers) {
    modifiers.emplace_back(modifier);
  }
  return json::Value(json::Object{{"vk", json::Value(spec.vk)},
                                  {"display", json::Value(spec.display)},
                                  {"modifiers", json::Value(std::move(modifiers))}});
}

GlobalConfig ParseGlobal(const json::Object& obj) {
  GlobalConfig g;
  g.language = JsonGetString(obj, "language", g.language);
  g.launchAtStartup = JsonGetBool(obj, "launchAtStartup", g.launchAtStartup);
  g.runElevatedTask = JsonGetBool(obj, "runElevatedTask", g.runElevatedTask);
  g.showMasterTrayIcon = JsonGetBool(obj, "showMasterTrayIcon", g.showMasterTrayIcon);
  g.masterLeftClickAction = JsonGetString(obj, "masterLeftClickAction", g.masterLeftClickAction);
  g.defaultClickBehavior = JsonGetString(obj, "defaultClickBehavior", g.defaultClickBehavior);
  g.clickDebounceMs = JsonGetInt(obj, "clickDebounceMs", g.clickDebounceMs);
  g.enableGlobalRightClickMin =
      JsonGetBool(obj, "enableGlobalRightClickMin", g.enableGlobalRightClickMin);
  g.enableGlobalHotkey = JsonGetBool(obj, "enableGlobalHotkey", g.enableGlobalHotkey);
  g.enableBossKey = JsonGetBool(obj, "enableBossKey", g.enableBossKey);
  g.bossKeyMuteAudio = JsonGetBool(obj, "bossKeyMuteAudio", g.bossKeyMuteAudio);
  g.shiftBypassModifier = JsonGetBool(obj, "shiftBypassModifier", g.shiftBypassModifier);
  g.restoreAllOnExit = JsonGetBool(obj, "restoreAllOnExit", g.restoreAllOnExit);
  g.crashRecoveryPolicy = JsonGetString(obj, "crashRecoveryPolicy", g.crashRecoveryPolicy);
  g.respectFullscreenDnd = JsonGetBool(obj, "respectFullscreenDnd", g.respectFullscreenDnd);
  g.useStableTrayGuids = JsonGetBool(obj, "useStableTrayGuids", g.useStableTrayGuids);
  g.virtualDesktopMode = JsonGetString(obj, "virtualDesktopMode", g.virtualDesktopMode);
  g.includeToolWindows = JsonGetBool(obj, "includeToolWindows", g.includeToolWindows);
  g.clickDebounceMs = JsonGetInt(obj, "clickDebounceMs", g.clickDebounceMs);
  if (auto it = obj.find("globalMinimizeHotkey"); it != obj.end()) {
    g.globalMinimizeHotkey = ParseHotkey(it->second.AsObject());
  }
  if (auto it = obj.find("bossKey"); it != obj.end()) {
    g.bossKey = ParseHotkey(it->second.AsObject());
  }
  return g;
}

RuleMatch ParseMatch(const json::Object& obj) {
  RuleMatch m;
  m.exeName = JsonGetString(obj, "exeName");
  m.exeFullPath = JsonGetString(obj, "exeFullPath");
  m.matchByFullPath = JsonGetBool(obj, "matchByFullPath", m.matchByFullPath);
  m.windowClass = JsonGetString(obj, "windowClass");
  m.titlePattern = JsonGetString(obj, "titlePattern", m.titlePattern);
  m.excludeTitlePattern = JsonGetString(obj, "excludeTitlePattern");
  return m;
}

RuleLaunch ParseLaunch(const json::Object& obj) {
  RuleLaunch l;
  l.exePath = JsonGetString(obj, "exePath");
  l.arguments = JsonGetString(obj, "arguments");
  l.workingDir = JsonGetString(obj, "workingDir");
  return l;
}

RuleBehavior ParseBehavior(const json::Object& obj) {
  RuleBehavior b;
  b.trayMode = JsonGetString(obj, "trayMode", b.trayMode);
  b.proxyVisibility = JsonGetString(obj, "proxyVisibility", b.proxyVisibility);
  b.leftClickAction = JsonGetString(obj, "leftClickAction", b.leftClickAction);
  b.interceptMinimize = JsonGetBool(obj, "interceptMinimize", b.interceptMinimize);
  b.interceptClose = JsonGetBool(obj, "interceptClose", b.interceptClose);
  b.interceptAltF4 = JsonGetBool(obj, "interceptAltF4", b.interceptAltF4);
  b.useUiaButtonDetection =
      JsonGetBool(obj, "useUiaButtonDetection", b.useUiaButtonDetection);
  b.hideOnStartup = JsonGetBool(obj, "hideOnStartup", b.hideOnStartup);
  b.startupDelayMs = JsonGetInt(obj, "startupDelayMs", b.startupDelayMs);
  b.autoHideIdleMinutes = JsonGetInt(obj, "autoHideIdleMinutes", b.autoHideIdleMinutes);
  b.hideOwnedPopups = JsonGetBool(obj, "hideOwnedPopups", b.hideOwnedPopups);
  b.windowGrouping = JsonGetString(obj, "windowGrouping", b.windowGrouping);
  b.participateBossKey = JsonGetBool(obj, "participateBossKey", b.participateBossKey);
  b.muteWhenInTray = JsonGetBool(obj, "muteWhenInTray", b.muteWhenInTray);
  b.flashOnActivity = JsonGetBool(obj, "flashOnActivity", b.flashOnActivity);
  b.watchdogRelaunch = JsonGetBool(obj, "watchdogRelaunch", b.watchdogRelaunch);
  b.watchdogDelayMs = JsonGetInt(obj, "watchdogDelayMs", b.watchdogDelayMs);
  b.watchdogHideAfterRelaunch =
      JsonGetBool(obj, "watchdogHideAfterRelaunch", b.watchdogHideAfterRelaunch);
  b.trimMemoryOnHide = JsonGetBool(obj, "trimMemoryOnHide", b.trimMemoryOnHide);
  b.alwaysOnTopWhenShown = JsonGetBool(obj, "alwaysOnTopWhenShown", b.alwaysOnTopWhenShown);
  return b;
}

AppRule ParseRule(const json::Object& obj) {
  AppRule rule;
  rule.id = JsonGetString(obj, "id");
  rule.displayName = JsonGetString(obj, "displayName");
  rule.enabled = JsonGetBool(obj, "enabled", rule.enabled);
  rule.trayGuid = JsonGetString(obj, "trayGuid");
  if (auto it = obj.find("match"); it != obj.end()) {
    rule.match = ParseMatch(it->second.AsObject());
  }
  if (auto it = obj.find("launch"); it != obj.end()) {
    rule.launch = ParseLaunch(it->second.AsObject());
  }
  if (auto it = obj.find("behavior"); it != obj.end()) {
    rule.behavior = ParseBehavior(it->second.AsObject());
  }
  return rule;
}

json::Object SerializeGlobal(const GlobalConfig& g) {
  json::Object obj;
  obj.emplace("language", json::Value(g.language));
  obj.emplace("theme", json::Value(g.theme));
  obj.emplace("launchAtStartup", json::Value(g.launchAtStartup));
  obj.emplace("runElevatedTask", json::Value(g.runElevatedTask));
  obj.emplace("showMasterTrayIcon", json::Value(g.showMasterTrayIcon));
  obj.emplace("masterLeftClickAction", json::Value(g.masterLeftClickAction));
  obj.emplace("defaultClickBehavior", json::Value(g.defaultClickBehavior));
  obj.emplace("clickDebounceMs", json::Value(g.clickDebounceMs));
  obj.emplace("enableGlobalRightClickMin", json::Value(g.enableGlobalRightClickMin));
  obj.emplace("enableGlobalHotkey", json::Value(g.enableGlobalHotkey));
  obj.emplace("enableBossKey", json::Value(g.enableBossKey));
  obj.emplace("bossKeyMuteAudio", json::Value(g.bossKeyMuteAudio));
  obj.emplace("shiftBypassModifier", json::Value(g.shiftBypassModifier));
  obj.emplace("restoreAllOnExit", json::Value(g.restoreAllOnExit));
  obj.emplace("crashRecoveryPolicy", json::Value(g.crashRecoveryPolicy));
  obj.emplace("respectFullscreenDnd", json::Value(g.respectFullscreenDnd));
  obj.emplace("useStableTrayGuids", json::Value(g.useStableTrayGuids));
  obj.emplace("virtualDesktopMode", json::Value(g.virtualDesktopMode));
  obj.emplace("includeToolWindows", json::Value(g.includeToolWindows));
  obj.emplace("globalMinimizeHotkey", SerializeHotkey(g.globalMinimizeHotkey));
  obj.emplace("bossKey", SerializeHotkey(g.bossKey));
  return obj;
}

}  // namespace

ConfigStore::ConfigStore(std::filesystem::path configPath)
    : path_(std::move(configPath)), backupPath_(path_) {
  backupPath_ += L".bak";
}

TrayNestConfig ConfigStore::DefaultConfig() {
  return TrayNestConfig{};
}

bool ConfigStore::ParseConfigJson(const std::string& text, TrayNestConfig& out) {
  try {
    const json::Value root = json::Parse(text);
    if (root.GetType() != json::Value::Type::Object) {
      return false;
    }
  const auto& obj = root.AsObject();
  out.schemaVersion = JsonGetInt(obj, "schemaVersion", 1);
  if (auto it = obj.find("global"); it != obj.end()) {
    out.global = ParseGlobal(it->second.AsObject());
  }
  out.rules.clear();
  if (auto it = obj.find("rules"); it != obj.end() && it->second.GetType() == json::Value::Type::Array) {
    std::unordered_set<std::string> seenIds;
    for (const auto& rv : it->second.AsArray()) {
      AppRule rule = ParseRule(rv.AsObject());
      // 同一 id 的规则只保留第一条:历史版本热重载测试与重复「开启收纳」曾把同 id
      // 规则反复写入(曾出现 8 条 m6-hot-reload-probe),导致托盘槽位互相顶掉。
      if (!rule.id.empty() && !seenIds.insert(rule.id).second) {
        continue;
      }
      out.rules.push_back(std::move(rule));
    }
  }
  return true;
  } catch (...) {
    return false;
  }
}

std::string ConfigStore::SerializeConfig(const TrayNestConfig& config) {
  json::Object root;
  root.emplace("schemaVersion", json::Value(config.schemaVersion));
  root.emplace("global", json::Value(SerializeGlobal(config.global)));
  json::Array rules;
  for (const auto& rule : config.rules) {
    json::Object r;
    r.emplace("id", json::Value(rule.id));
    r.emplace("displayName", json::Value(rule.displayName));
    r.emplace("enabled", json::Value(rule.enabled));
    r.emplace("trayGuid", json::Value(rule.trayGuid));
    json::Object match;
    match.emplace("exeName", json::Value(rule.match.exeName));
    match.emplace("exeFullPath", json::Value(rule.match.exeFullPath));
    match.emplace("matchByFullPath", json::Value(rule.match.matchByFullPath));
    match.emplace("windowClass", json::Value(rule.match.windowClass));
    match.emplace("titlePattern", json::Value(rule.match.titlePattern));
    match.emplace("excludeTitlePattern", json::Value(rule.match.excludeTitlePattern));
    r.emplace("match", json::Value(std::move(match)));
    json::Object launch;
    launch.emplace("exePath", json::Value(rule.launch.exePath));
    launch.emplace("arguments", json::Value(rule.launch.arguments));
    launch.emplace("workingDir", json::Value(rule.launch.workingDir));
    r.emplace("launch", json::Value(std::move(launch)));
    json::Object behavior;
    behavior.emplace("trayMode", json::Value(rule.behavior.trayMode));
    behavior.emplace("proxyVisibility", json::Value(rule.behavior.proxyVisibility));
    behavior.emplace("leftClickAction", json::Value(rule.behavior.leftClickAction));
    behavior.emplace("interceptAltF4", json::Value(rule.behavior.interceptAltF4));
    behavior.emplace("useUiaButtonDetection", json::Value(rule.behavior.useUiaButtonDetection));
    behavior.emplace("hideOnStartup", json::Value(rule.behavior.hideOnStartup));
    behavior.emplace("startupDelayMs", json::Value(rule.behavior.startupDelayMs));
    behavior.emplace("autoHideIdleMinutes", json::Value(rule.behavior.autoHideIdleMinutes));
    behavior.emplace("hideOwnedPopups", json::Value(rule.behavior.hideOwnedPopups));
    behavior.emplace("windowGrouping", json::Value(rule.behavior.windowGrouping));
    behavior.emplace("participateBossKey", json::Value(rule.behavior.participateBossKey));
    behavior.emplace("muteWhenInTray", json::Value(rule.behavior.muteWhenInTray));
    behavior.emplace("flashOnActivity", json::Value(rule.behavior.flashOnActivity));
    behavior.emplace("watchdogRelaunch", json::Value(rule.behavior.watchdogRelaunch));
    behavior.emplace("watchdogDelayMs", json::Value(rule.behavior.watchdogDelayMs));
    behavior.emplace("watchdogHideAfterRelaunch", json::Value(rule.behavior.watchdogHideAfterRelaunch));
    behavior.emplace("trimMemoryOnHide", json::Value(rule.behavior.trimMemoryOnHide));
    behavior.emplace("alwaysOnTopWhenShown", json::Value(rule.behavior.alwaysOnTopWhenShown));
    behavior.emplace("interceptMinimize", json::Value(rule.behavior.interceptMinimize));
    behavior.emplace("interceptClose", json::Value(rule.behavior.interceptClose));
    r.emplace("behavior", json::Value(std::move(behavior)));
    rules.push_back(json::Value(std::move(r)));
  }
  root.emplace("rules", json::Value(std::move(rules)));
  return json::Serialize(json::Value(std::move(root)), true);
}

ConfigLoadResult ConfigStore::Load() {
  ConfigLoadResult result;
  result.config = DefaultConfig();

  std::string primary = ReadFileUtf8(path_);
  if (!primary.empty() && ParseConfigJson(primary, result.config)) {
    result.message = "loaded primary config";
    return result;
  }

  std::string backup = ReadFileUtf8(backupPath_);
  if (!backup.empty() && ParseConfigJson(backup, result.config)) {
    result.usedBackup = true;
    result.message = "restored from .bak";
    return result;
  }

  result.message = primary.empty() ? "missing config, using defaults" : "corrupt config, using defaults";
  result.config = DefaultConfig();
  return result;
}

bool ConfigStore::Save(const TrayNestConfig& config) {
  const std::string serialized = SerializeConfig(config);
  if (!AtomicWriteFileUtf8(path_, serialized)) {
    return false;
  }
  AtomicWriteFileUtf8(backupPath_, serialized);
  return true;
}

std::optional<AppRule> ConfigStore::ParseAhkPreset(const std::filesystem::path& scriptPath) {
  std::error_code ec;
  constexpr std::uintmax_t kMaxPresetBytes = 1024 * 1024;
  const auto bytes = std::filesystem::file_size(scriptPath, ec);
  if (ec || bytes > kMaxPresetBytes) {
    return std::nullopt;
  }
  std::string text = ReadFileUtf8(scriptPath);
  if (text.starts_with("\xFF\xFE")) {
    std::wstring wide;
    for (std::size_t i = 2; i + 1 < text.size(); i += 2) {
      wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(text[i]) |
                                         (static_cast<unsigned char>(text[i + 1]) << 8)));
    }
    text = WideToUtf8(wide);
  } else if (text.starts_with("\xEF\xBB\xBF")) {
    text.erase(0, 3);
  }
  if (text.empty() || Utf8ToWide(text).empty()) {
    return std::nullopt;
  }

  static const std::regex assignment(
      R"ahk(^[ \t]*([A-Za-z_][A-Za-z0-9_]*)[ \t]*:=[ \t]*"([^"]+)"[ \t]*(?:;.*)?$)ahk");
  std::istringstream lines(text);
  std::string line, exePath, preferredExePath, projectPath;
  bool ambiguous = false;
  bool preferredAmbiguous = false;
  bool inBlockComment = false;
  while (std::getline(lines, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    const auto start = line.find_first_not_of(" \t");
    if (start == std::string::npos) {
      continue;
    }
    const auto syntax = std::string_view(line).substr(start);
    if (syntax.starts_with("/*")) {
      inBlockComment = true;
    }
    if (inBlockComment) {
      if (syntax.starts_with("*/") || syntax.ends_with("*/")) {
        inBlockComment = false;
      }
      continue;
    }
    std::smatch match;
    if (line.size() > 4096 || !std::regex_match(line, match, assignment)) {
      continue;
    }
    const std::string name = ToLowerAscii(match[1].str());
    const std::string value = match[2].str();
    if (value.find_first_of("\0\x60", 0, 2) != std::string::npos) {
      continue;
    }
    const auto path = std::filesystem::path(Utf8ToWide(value));
    if (!path.is_absolute()) {
      continue;
    }
    if (ToLowerAscii(value).ends_with(".exe")) {
      ambiguous |= !exePath.empty() && exePath != value;
      exePath = value;
      if (name == "exe" || name.ends_with("_exe")) {
        preferredAmbiguous |= !preferredExePath.empty() && preferredExePath != value;
        preferredExePath = value;
      }
    } else if (name == "rpp" && ToLowerAscii(value).ends_with(".rpp")) {
      projectPath = value;
    }
  }
  if ((!preferredExePath.empty() && preferredAmbiguous) ||
      (preferredExePath.empty() && (exePath.empty() || ambiguous))) {
    return std::nullopt;
  }
  if (!preferredExePath.empty()) {
    exePath = preferredExePath;
  }

  AppRule rule;
  rule.match.exeName = PathBasename(exePath);
  const auto exeKey = ToLowerAscii(rule.match.exeName);
  rule.id = "ahk-" + exeKey;
  rule.displayName = rule.match.exeName.substr(0, rule.match.exeName.size() - 4);
  rule.launch.exePath = exePath;
  // Keep the identity and project argument of rules created by the original importer.
  if (exeKey == "reaper.exe") {
    rule.id = "reaper-import";
    rule.match.windowClass = "REAPERwnd";
    rule.displayName = "REAPER";
    if (!projectPath.empty()) {
      rule.launch.arguments = "-nosplash \"" + projectPath + "\"";
      rule.launch.workingDir = WideToUtf8(std::filesystem::path(Utf8ToWide(projectPath))
                                           .parent_path().native());
    }
  }
  return rule;
}

bool ConfigStore::SanitizeRuntimeRules(TrayNestConfig& cfg, bool testTargetAvailable,
                                       bool dropTestResidue) {
  auto lowerCopy = [](std::string s) {
    for (char& c : s) {
      if (c >= 'A' && c <= 'Z') {
        c = static_cast<char>(c - 'A' + 'a');
      }
    }
    return s;
  };
  const std::size_t before = cfg.rules.size();
  std::unordered_set<std::string> seenIds;
  bool removed = false;
  auto drop = [&](std::vector<AppRule>::iterator& it) {
    it = cfg.rules.erase(it);
    removed = true;
  };
  for (auto it = cfg.rules.begin(); it != cfg.rules.end();) {
    const AppRule& r = *it;
    const std::string exe = lowerCopy(r.match.exeName);
    const std::string cls = r.match.windowClass;

    const bool selfExe = exe == "traynest.exe" || exe == "trayguard.exe";
    const bool selfClass = cls == "TrayNestSettingsWindow" || cls == "TrayGuardSettingsWindow" ||
                           cls == "TrayNestMessageSink" || cls == "TrayGuardMessageSink" ||
                           cls == "TrayNestQuickSwitcher" || cls == "TrayNestWindowSpy" ||
                           cls == "TrayGuardQuickSwitcher" || cls == "TrayGuardWindowSpy";
    const bool testJunkId =
        dropTestResidue && (r.id == "m6-hot-reload-probe" || r.id == "user-M6HotReloadProbe.exe");
    const bool staleBuiltin = r.id == "builtin-test-target" && !testTargetAvailable;

    if (selfExe || selfClass || testJunkId || staleBuiltin) {
      drop(it);
      continue;
    }
    if (!r.id.empty() && !seenIds.insert(r.id).second) {
      drop(it);
      continue;
    }
    if (r.match.exeName.empty() && r.match.windowClass.empty() && r.match.exeFullPath.empty()) {
      // 完全空匹配的规则会命中所有窗口,属于损坏数据。
      drop(it);
      continue;
    }
    ++it;
  }
  (void)before;
  return removed;
}

}  // namespace traynest
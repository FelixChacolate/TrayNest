#include "test_macros.hpp"

#include "ipc/pipe_server.hpp"
#include "rules/config_model.hpp"
#include "rules/config_store.hpp"
#include "rules/hidden_state.hpp"

#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <vector>

void RegisterConfigStoreTests() {}

TRAYNEST_TEST(ConfigStoreBackupRecovery) {
  const auto dir = std::filesystem::temp_directory_path() / "traynest_test_cfg";
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);

  traynest::TrayNestConfig cfg = traynest::ConfigStore::DefaultConfig();
  cfg.rules.push_back({});
  cfg.rules.back().id = "rule-a";
  cfg.rules.back().match.exeName = "demo.exe";

  const auto path = dir / "config.json";
  traynest::ConfigStore store(path);
  TRAYNEST_ASSERT(store.Save(cfg));

  {
    std::ofstream corrupt(path, std::ios::trunc);
    corrupt << "{ not json";
  }

  const auto loaded = store.Load();
  TRAYNEST_ASSERT(loaded.usedBackup);
  TRAYNEST_ASSERT(!loaded.config.rules.empty());
  TRAYNEST_ASSERT(loaded.config.rules[0].id == "rule-a");

  std::filesystem::remove_all(dir, ec);
}

TRAYNEST_TEST(HiddenStateProcessIdentityValidation) {
  traynest::HiddenWindowRecord rec;
  rec.pid = 100;
  rec.processCreateTimeUtc = 133772118001234567LL;
  TRAYNEST_ASSERT(traynest::HiddenStateStore::ValidateProcessIdentity(rec, 100, 133772118001234567LL));
  TRAYNEST_ASSERT(!traynest::HiddenStateStore::ValidateProcessIdentity(rec, 101, 133772118001234567LL));

  const auto dir = std::filesystem::temp_directory_path() / "traynest_test_hidden";
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  traynest::HiddenStateStore hs(dir / "hidden_state.json");
  traynest::HiddenStateDocument doc;
  doc.version = 1;
  doc.daemonPid = 42;
  doc.updatedAtUtc = "2026-11-28T06:30:00Z";
  doc.hiddenWindows.push_back(rec);
  TRAYNEST_ASSERT(hs.Save(doc));
  const auto loaded = hs.Load();
  TRAYNEST_ASSERT(loaded);
  TRAYNEST_ASSERT(loaded->hiddenWindows[0].processCreateTimeUtc == rec.processCreateTimeUtc);
  std::filesystem::remove_all(dir, ec);
}

TRAYNEST_TEST(ParseReaperTrayAhkImport) {
  const auto rule = traynest::ConfigStore::ParseAhkPreset(L"tests/fixtures/reaper-preset.ahk");
  TRAYNEST_ASSERT(rule);
  TRAYNEST_ASSERT(rule->match.exeName == "reaper.exe");
  TRAYNEST_ASSERT(rule->launch.arguments.find("Example.rpp") != std::string::npos);
}

TRAYNEST_TEST(OneClickNestPresetAppliesFullBehaviorBundle) {
  traynest::AppRule rule;
  rule.match.exeName = "notepad.exe";
  rule.enabled = false;
  rule.behavior.interceptMinimize = false;
  rule.behavior.interceptClose = false;
  rule.behavior.interceptAltF4 = false;
  traynest::ApplyOneClickNestPreset(rule);
  TRAYNEST_ASSERT(rule.enabled);
  TRAYNEST_ASSERT(rule.behavior.interceptMinimize);
  TRAYNEST_ASSERT(rule.behavior.interceptClose);
  TRAYNEST_ASSERT(rule.behavior.interceptAltF4);
  TRAYNEST_ASSERT(rule.behavior.trayMode == "ProxyPerApp");
  TRAYNEST_ASSERT(rule.behavior.participateBossKey);
  TRAYNEST_ASSERT(rule.behavior.useUiaButtonDetection);
}

TRAYNEST_TEST(ParseCliRestoreAll) {
  wchar_t a0[] = L"TrayNest.exe";
  wchar_t a1[] = L"--restore-all";
  wchar_t* argv[] = {a0, a1};
  const auto cli = traynest::ipc::ParseCli(2, argv);
  TRAYNEST_ASSERT(cli.command == traynest::ipc::CliCommand::RestoreAll);
}

TRAYNEST_TEST(ConfigParseDedupesDuplicateRuleIds) {
  const char* text =
      R"({"schemaVersion":1,"global":{},"rules":[)"
      R"({"id":"dup","match":{"exeName":"a.exe"}},)"
      R"({"id":"dup","match":{"exeName":"b.exe"}},)"
      R"({"id":"other","match":{"exeName":"c.exe"}}]})";
  traynest::TrayNestConfig cfg;
  TRAYNEST_ASSERT(traynest::ConfigStore::ParseConfigJson(text, cfg));
  TRAYNEST_ASSERT(cfg.rules.size() == 2);
  TRAYNEST_ASSERT(cfg.rules[0].id == "dup" && cfg.rules[0].match.exeName == "a.exe");
  TRAYNEST_ASSERT(cfg.rules[1].id == "other");
}

TRAYNEST_TEST(ConfigSanitizeDropsSelfTestJunkAndBrokenRules) {
  traynest::TrayNestConfig cfg;
  auto mk = [](const char* id, const char* exe, const char* cls) {
    traynest::AppRule r;
    r.id = id;
    r.match.exeName = exe;
    r.match.windowClass = cls;
    return r;
  };
  cfg.rules.push_back(mk("app-TrayNest.exe", "TrayNest.exe", "TrayNestSettingsWindow"));
  cfg.rules.push_back(mk("x-selfclass", "whatever.exe", "TrayGuardSettingsWindow"));
  cfg.rules.push_back(mk("m6-hot-reload-probe", "M6HotReloadProbe.exe", ""));
  cfg.rules.push_back(mk("empty-match", "", ""));
  cfg.rules.push_back(mk("good", "reaper.exe", "REAPERwnd"));
  cfg.rules.push_back(mk("good", "dup-killer.exe", ""));

  const bool changed = traynest::ConfigStore::SanitizeRuntimeRules(cfg, false, true);
  TRAYNEST_ASSERT(changed);
  TRAYNEST_ASSERT(cfg.rules.size() == 1);
  TRAYNEST_ASSERT(cfg.rules[0].match.exeName == "reaper.exe");

  // builtin-test-target:测试靶不存在时清除,存在时保留。
  traynest::TrayNestConfig cfg2;
  cfg2.rules.push_back(mk("builtin-test-target", "TrayNestTestTarget.exe", ""));
  TRAYNEST_ASSERT(traynest::ConfigStore::SanitizeRuntimeRules(cfg2, false, true));
  TRAYNEST_ASSERT(cfg2.rules.empty());
  cfg2.rules.push_back(mk("builtin-test-target", "TrayNestTestTarget.exe", ""));
  TRAYNEST_ASSERT(!traynest::ConfigStore::SanitizeRuntimeRules(cfg2, true, true));
  TRAYNEST_ASSERT(cfg2.rules.size() == 1);

  // dropTestResidue=false(热重载路径)时保留 probe 规则,保证 M6 热重载语义。
  traynest::TrayNestConfig cfg3;
  cfg3.rules.push_back(mk("m6-hot-reload-probe", "M6HotReloadProbe.exe", ""));
  TRAYNEST_ASSERT(!traynest::ConfigStore::SanitizeRuntimeRules(cfg3, true, false));
  TRAYNEST_ASSERT(cfg3.rules.size() == 1);
}
TRAYNEST_TEST(ConfigStoreKeepsHotkeysAndUnicodePaths) {
  const auto base = std::filesystem::temp_directory_path() /
                    (L"TrayNest-配置-" + std::to_wstring(GetCurrentProcessId()));
  traynest::ConfigStore store(base / L"config.json");
  auto config = traynest::ConfigStore::DefaultConfig();
  config.global.bossKey = {{"Ctrl", "Shift"}, 'Q', "Ctrl+Shift+Q"};
  config.global.clickDebounceMs = 470;
  TRAYNEST_ASSERT(store.Save(config));
  const auto loaded = store.Load();
  TRAYNEST_ASSERT(loaded.config.global.bossKey.vk == 'Q');
  TRAYNEST_ASSERT(loaded.config.global.bossKey.modifiers == config.global.bossKey.modifiers);
  TRAYNEST_ASSERT(loaded.config.global.clickDebounceMs == 470);
  std::filesystem::remove(store.Path());
  std::filesystem::remove(store.BackupPath());
  std::filesystem::remove(base);
}

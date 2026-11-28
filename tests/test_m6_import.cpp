#include "test_macros.hpp"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <vector>

#include "core/paths.hpp"
#include "rules/config_store.hpp"

void RegisterM6ImportTests() { (void)TestRegistry(); }

namespace {

std::filesystem::path Exe(const wchar_t* n) { return std::filesystem::path(L"build") / n; }

bool Spawn(const std::filesystem::path& exe, const std::wstring& args, PROCESS_INFORMATION* pi) {
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  return CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, pi) !=
         FALSE;
}

void RunTrayNestCli(const std::wstring& args) {
  PROCESS_INFORMATION pi{};
  if (!Spawn(Exe(L"TrayNest.exe"), args, &pi)) {
    return;
  }
  WaitForSingleObject(pi.hProcess, 10000);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
}

void StopExistingDaemon() {
  for (int attempt = 0; attempt < 25; ++attempt) {
    if (FindWindowW(traynest::SinkClassName().c_str(), nullptr) == nullptr) {
      break;
    }
    RunTrayNestCli(L"--exit");
    Sleep(200);
  }
}

bool ConfigHasReaperRule() {
  const auto ctx = traynest::ResolvePathContext(traynest::ConfigLocationMode::Auto);
  traynest::ConfigStore store(ctx.configFile);
  const auto loaded = store.Load();
  for (const auto& rule : loaded.config.rules) {
    if (rule.match.exeName == "reaper.exe") {
      return true;
    }
  }
  return false;
}

}  // namespace

TRAYNEST_TEST(M6ImportReaperAhkRaisesRuleCount) {
  TRAYNEST_ASSERT(std::filesystem::exists(L"tests/fixtures/reaper-preset.ahk"));
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(2500);
  RunTrayNestCli(L"--import-ahk \"" + std::filesystem::absolute(L"tests/fixtures/reaper-preset.ahk").native() + L"\"");
  Sleep(600);
  TRAYNEST_ASSERT(ConfigHasReaperRule());

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
TRAYNEST_TEST(M6ImportGenericAhkFromUnicodeDirectory) {
  const auto ctx = traynest::ResolvePathContext(traynest::ConfigLocationMode::Auto);
  const auto dir = ctx.configDir / L"任意目录";
  std::filesystem::create_directories(dir);
  const auto script = dir / L"自定义收纳.ahk";
  {
    std::ofstream out(script, std::ios::binary);
    out << "\xEF\xBB\xBF; Example only\n"
           "/*\nOTHER_EXE := \"C:\\Example\\Ignored.exe\"\n*/\n"
           "APP_EXE := \"C:\\中文目录\\普通应用.exe\" ; comment\n";
  }

  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(800);
  RunTrayNestCli(L"--import \"" + script.native() + L"\"");
  const auto loaded = traynest::ConfigStore(ctx.configFile).Load();
  bool imported = false;
  for (const auto& rule : loaded.config.rules) {
    if (rule.match.exeName == "普通应用.exe") {
      imported = rule.launch.exePath == "C:\\中文目录\\普通应用.exe" &&
                 rule.behavior.interceptMinimize;
    }
  }
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 5000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
  TRAYNEST_ASSERT(imported);
}

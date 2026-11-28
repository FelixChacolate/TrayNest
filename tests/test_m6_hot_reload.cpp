#include "ipc/pipe_server.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/paths.hpp"
#include "rules/config_store.hpp"

void RegisterM6HotReloadTests() { (void)TestRegistry(); }

namespace {

std::filesystem::path Exe(const wchar_t* n) { return std::filesystem::path(L"build") / n; }

int ParseRulesCount(const std::string& json) {
  const auto pos = json.find("\"rules\"");
  if (pos == std::string::npos) {
    return -1;
  }
  const auto colon = json.find(':', pos);
  if (colon == std::string::npos) {
    return -1;
  }
  return std::atoi(json.c_str() + static_cast<int>(colon) + 1);
}

void SendPipeCommand(const char* cmd) {
  HANDLE pipe = CreateFileW(traynest::ipc::IpcPipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                            nullptr, OPEN_EXISTING, 0, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    return;
  }
  const std::string line = std::string(cmd) + "\n";
  DWORD written = 0;
  WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
  char buf[512]{};
  DWORD read = 0;
  ReadFile(pipe, buf, sizeof(buf) - 1, &read, nullptr);
  CloseHandle(pipe);
}

std::string FetchStatusViaPipe() {
  HANDLE pipe = CreateFileW(traynest::ipc::IpcPipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                            nullptr, OPEN_EXISTING, 0, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    return {};
  }
  const char* line = "STATUS\n";
  DWORD written = 0;
  WriteFile(pipe, line, strlen(line), &written, nullptr);
  std::string out;
  char chunk[512];
  DWORD read = 0;
  while (ReadFile(pipe, chunk, sizeof(chunk) - 1, &read, nullptr) && read > 0) {
    out.append(chunk, chunk + read);
    if (out.find('\n') != std::string::npos) {
      break;
    }
  }
  CloseHandle(pipe);
  return out;
}

bool Spawn(const std::filesystem::path& exe, const std::wstring& args, PROCESS_INFORMATION* pi) {
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  return CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, pi) !=
         FALSE;
}

void StopExistingDaemon() {
  for (int attempt = 0; attempt < 25; ++attempt) {
    HWND sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
    if (sink == nullptr) {
      break;
    }
    PROCESS_INFORMATION pi{};
    Spawn(Exe(L"TrayNest.exe"), L"--exit", &pi);
    WaitForSingleObject(pi.hProcess, 8000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    Sleep(200);
  }
  Sleep(300);
}

void RemoveProbeRules() {
  const auto paths = traynest::ResolvePathContext(traynest::ConfigLocationMode::Auto);
  traynest::ConfigStore store(paths.configFile);
  auto loaded = store.Load();
  auto cfg = loaded.config;
  const auto before = cfg.rules.size();
  for (auto it = cfg.rules.begin(); it != cfg.rules.end();) {
    if (it->id == "m6-hot-reload-probe") {
      it = cfg.rules.erase(it);
    } else {
      ++it;
    }
  }
  if (cfg.rules.size() != before) {
    store.Save(cfg);
  }
}

}  // namespace

TRAYNEST_TEST(M6ConfigHotReloadAddsRule) {
  StopExistingDaemon();
  RemoveProbeRules();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  HWND sink = nullptr;
  for (int i = 0; i < 50; ++i) {
    sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
    if (sink != nullptr) {
      break;
    }
    Sleep(150);
  }
  TRAYNEST_ASSERT(sink != nullptr);

  const std::string before = FetchStatusViaPipe();
  const int beforeCount = ParseRulesCount(before);
  TRAYNEST_ASSERT(beforeCount >= 0);

  const auto paths = traynest::ResolvePathContext(traynest::ConfigLocationMode::Auto);
  traynest::ConfigStore store(paths.configFile);
  const auto loaded = store.Load();
  traynest::TrayNestConfig cfg = loaded.config;
  traynest::AppRule rule;
  rule.id = "m6-hot-reload-probe";
  rule.match.exeName = "M6HotReloadProbe.exe";
  rule.behavior.interceptMinimize = true;
  cfg.rules.push_back(std::move(rule));
  TRAYNEST_ASSERT(store.Save(cfg));

  SendPipeCommand("RELOAD_CONFIG");
  Sleep(400);

  const std::string after = FetchStatusViaPipe();
  const int afterCount = ParseRulesCount(after);
  TRAYNEST_ASSERT(afterCount == beforeCount + 1);
  TRAYNEST_ASSERT(after.find("M6HotReloadProbe.exe") != std::string::npos);

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
  RemoveProbeRules();
}

// 回归:守护进程必须能在 --exit 后 5 秒内干净退出。
// 历史 bug:StopPipeServer 唤醒哨兵发 "EXIT",管道线程再 SendMessage 回已停泵的
// 主窗口 → 死锁,进程带着全部托盘图标永久卡活,形成左右键无反应的僵尸图标。
TRAYNEST_TEST(M6DaemonExitCompletesWithoutHang) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  HWND sink = nullptr;
  for (int i = 0; i < 50; ++i) {
    sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
    if (sink != nullptr) {
      break;
    }
    Sleep(150);
  }
  TRAYNEST_ASSERT(sink != nullptr);

  PROCESS_INFORMATION exiter{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--exit", &exiter));
  WaitForSingleObject(exiter.hProcess, 8000);
  CloseHandle(exiter.hThread);
  CloseHandle(exiter.hProcess);

  const DWORD waited = WaitForSingleObject(guard.hProcess, 5000);
  TRAYNEST_ASSERT(waited == WAIT_OBJECT_0);
  if (waited != WAIT_OBJECT_0) {
    TerminateProcess(guard.hProcess, 0);
  }
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
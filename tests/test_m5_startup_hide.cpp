#include "core/paths.hpp"
#include "ipc/pipe_server.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <vector>

void RegisterM5StartupHideTests() { (void)TestRegistry(); }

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

void SendPipeCommand(const char* cmd) {
  HANDLE pipe = CreateFileW(traynest::ipc::IpcPipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                            nullptr, OPEN_EXISTING, 0, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    return;
  }
  const std::string line = std::string(cmd) + "\n";
  DWORD written = 0;
  WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
  char buf[64]{};
  DWORD read = 0;
  ReadFile(pipe, buf, sizeof(buf) - 1, &read, nullptr);
  CloseHandle(pipe);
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

HWND FindTargetWindow() { return FindWindowW(L"TrayNestTestTargetClass", L"TrayNest Test Target"); }

void StopExistingDaemon() {
  for (int attempt = 0; attempt < 25; ++attempt) {
    HWND sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
    if (sink == nullptr) {
      break;
    }
    RunTrayNestCli(L"--exit");
    Sleep(200);
    sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
    if (sink != nullptr) {
      DWORD pid = 0;
      GetWindowThreadProcessId(sink, &pid);
      HANDLE proc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
      if (proc != nullptr) {
        TerminateProcess(proc, 0);
        CloseHandle(proc);
      }
      Sleep(200);
    }
  }
  Sleep(300);
}

}  // namespace

TRAYNEST_TEST(M5HideOnStartupAutoEntersTray) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(3500);
  SendPipeCommand("ENABLE_TEST_STARTUP_HIDE");
  Sleep(200);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  HWND hwnd = nullptr;
  for (int i = 0; i < 40; ++i) {
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && IsWindowVisible(hwnd)) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(hwnd != nullptr);
  TRAYNEST_ASSERT(IsWindowVisible(hwnd));

  bool hidden = false;
  for (int i = 0; i < 50; ++i) {
    Sleep(200);
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && !IsWindowVisible(hwnd)) {
      hidden = true;
      break;
    }
  }
  TRAYNEST_ASSERT(hidden);

  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
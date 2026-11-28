#include "core/paths.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <vector>

void RegisterGuiLaunchTests() { (void)TestRegistry(); }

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
  WaitForSingleObject(pi.hProcess, 15000);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
}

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

TRAYNEST_TEST(M6DoubleClickOpensSettingsOnLaunch) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"", &guard));
  HWND settings = nullptr;
  for (int i = 0; i < 60; ++i) {
    settings = FindWindowW(L"TrayNestSettingsWindow", nullptr);
    if (settings != nullptr) {
      break;
    }
    Sleep(150);
  }
  TRAYNEST_ASSERT(settings != nullptr);
  HWND sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
  TRAYNEST_ASSERT(sink != nullptr);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 12000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M6SecondInstanceWithoutArgsOpensSettings) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"", &guard));
  for (int i = 0; i < 40; ++i) {
    if (FindWindowW(L"TrayNestSettingsWindow", nullptr) != nullptr) {
      break;
    }
    Sleep(150);
  }
  PROCESS_INFORMATION second{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"", &second));
  WaitForSingleObject(second.hProcess, 10000);
  CloseHandle(second.hThread);
  CloseHandle(second.hProcess);
  HWND settings = FindWindowW(L"TrayNestSettingsWindow", nullptr);
  TRAYNEST_ASSERT(settings != nullptr);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 12000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M6SilentLaunchKeepsSettingsClosed) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(3500);
  TRAYNEST_ASSERT(FindWindowW(traynest::SinkClassName().c_str(), nullptr) != nullptr);
  TRAYNEST_ASSERT(FindWindowW(L"TrayNestSettingsWindow", nullptr) == nullptr);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 12000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
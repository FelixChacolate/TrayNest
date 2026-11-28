#include "core/paths.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <thread>
#include <vector>

void RegisterM6QuickSwitcherTests() { (void)TestRegistry(); }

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
  Sleep(200);
}

HWND FindTarget() {
  return FindWindowW(L"TrayNestTestTargetClass", L"TrayNest Test Target");
}

}  // namespace

TRAYNEST_TEST(M6QuickSwitcherShowsHiddenList) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(2500);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(600);
  HWND hwnd = FindTarget();
  TRAYNEST_ASSERT(hwnd != nullptr);
  ShowWindow(hwnd, SW_MINIMIZE);
  for (int i = 0; i < 50; ++i) {
    Sleep(100);
    if (!IsWindowVisible(hwnd)) {
      break;
    }
  }
  TRAYNEST_ASSERT(!IsWindowVisible(hwnd));

  std::atomic<bool> cliDone{false};
  HWND qs = nullptr;
  std::thread cli([&] {
    RunTrayNestCli(L"--quick");
    cliDone = true;
  });
  for (int i = 0; i < 60; ++i) {
    qs = FindWindowW(L"TrayNestQuickSwitcher", nullptr);
    if (qs != nullptr) {
      break;
    }
    Sleep(50);
  }
  cli.join();
  TRAYNEST_ASSERT(qs != nullptr && IsWindow(qs));
  PostMessageW(qs, WM_KEYDOWN, VK_ESCAPE, 0);

  StopExistingDaemon();
  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
#include "core/paths.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <vector>

void RegisterM4GlobalMinimizeTests() { (void)TestRegistry(); }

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

HWND FindTarget() {
  return FindWindowW(L"TrayNestTestTargetClass", L"TrayNest Test Target");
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

TRAYNEST_TEST(M4GlobalMinimizeHotkeyHidesTarget) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(4000);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  HWND hwnd = nullptr;
  for (int i = 0; i < 40; ++i) {
    hwnd = FindTarget();
    if (hwnd != nullptr) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(hwnd != nullptr);
  SetForegroundWindow(hwnd);
  Sleep(250);

  INPUT keys[6]{};
  keys[0].type = INPUT_KEYBOARD;
  keys[0].ki.wVk = VK_CONTROL;
  keys[1].type = INPUT_KEYBOARD;
  keys[1].ki.wVk = VK_MENU;
  keys[2].type = INPUT_KEYBOARD;
  keys[2].ki.wVk = 'M';
  keys[3].type = INPUT_KEYBOARD;
  keys[3].ki.wVk = 'M';
  keys[3].ki.dwFlags = KEYEVENTF_KEYUP;
  keys[4].type = INPUT_KEYBOARD;
  keys[4].ki.wVk = VK_MENU;
  keys[4].ki.dwFlags = KEYEVENTF_KEYUP;
  keys[5].type = INPUT_KEYBOARD;
  keys[5].ki.wVk = VK_CONTROL;
  keys[5].ki.dwFlags = KEYEVENTF_KEYUP;
  SendInput(6, keys, sizeof(INPUT));

  bool hidden = false;
  for (int i = 0; i < 40; ++i) {
    Sleep(100);
    hwnd = FindTarget();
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
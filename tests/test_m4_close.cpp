#include "core/paths.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <vector>

void RegisterM4CloseTests() { (void)TestRegistry(); }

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

HWND FindTargetHwnd() {
  return FindWindowW(L"TrayNestTestTargetClass", L"TrayNest Test Target");
}

bool FindCloseClickPoint(HWND hwnd, POINT* out) {
  RECT rc{};
  if (!GetWindowRect(hwnd, &rc)) {
    return false;
  }
  for (int y = rc.top + 4; y < rc.top + 120; y += 2) {
    for (int x = rc.right - 4; x > rc.left + (rc.right - rc.left) / 2; x -= 2) {
      if (SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(x, y)) == HTCLOSE) {
        out->x = x;
        out->y = y;
        return true;
      }
    }
  }
  out->x = rc.right - 20;
  out->y = rc.top + 15;
  return true;
}

void ClickTitlebarClose(HWND hwnd) {
  POINT click{};
  if (!FindCloseClickPoint(hwnd, &click)) {
    return;
  }
  SetForegroundWindow(hwnd);
  Sleep(250);
  SetCursorPos(click.x, click.y);
  INPUT down{};
  down.type = INPUT_MOUSE;
  down.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
  INPUT up{};
  up.type = INPUT_MOUSE;
  up.mi.dwFlags = MOUSEEVENTF_LEFTUP;
  SendInput(1, &down, sizeof(INPUT));
  Sleep(150);
  SendInput(1, &up, sizeof(INPUT));
}

bool WaitTargetHiddenAlive(HANDLE targetProc) {
  for (int i = 0; i < 80; ++i) {
    Sleep(75);
    HWND hwnd = FindTargetHwnd();
    if (hwnd == nullptr) {
      DWORD code = STILL_ACTIVE;
      if (GetExitCodeProcess(targetProc, &code) && code != STILL_ACTIVE) {
        return false;
      }
      continue;
    }
    if (!IsWindowVisible(hwnd)) {
      DWORD code = STILL_ACTIVE;
      GetExitCodeProcess(targetProc, &code);
      return code == STILL_ACTIVE;
    }
  }
  return false;
}

void KillStrayTestTargets() {
  for (int i = 0; i < 20; ++i) {
    HWND hwnd = FindTargetHwnd();
    if (hwnd == nullptr) {
      break;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    HANDLE proc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (proc != nullptr) {
      TerminateProcess(proc, 0);
      CloseHandle(proc);
    }
    Sleep(100);
  }
}

void StopExistingDaemon() {
  KillStrayTestTargets();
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

TRAYNEST_TEST(M4CloseClickKeepsProcessAliveAndHides) {
  bool passed = false;
  for (int attempt = 0; attempt < 2 && !passed; ++attempt) {
    StopExistingDaemon();
    PROCESS_INFORMATION guard{};
    if (!Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard)) {
      continue;
    }
    Sleep(4000);
    PROCESS_INFORMATION target{};
    if (!Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target)) {
      TerminateProcess(guard.hProcess, 0);
      CloseHandle(guard.hThread);
      CloseHandle(guard.hProcess);
      continue;
    }
    Sleep(800);
    HWND hwnd = nullptr;
    for (int i = 0; i < 40; ++i) {
      hwnd = FindTargetHwnd();
      if (hwnd != nullptr) {
        break;
      }
      Sleep(100);
    }
    if (hwnd == nullptr) {
      TerminateProcess(target.hProcess, 0);
      CloseHandle(target.hThread);
      CloseHandle(target.hProcess);
      StopExistingDaemon();
      continue;
    }

    RunTrayNestCli(L"--simulate-close");
    passed = WaitTargetHiddenAlive(target.hProcess);
    if (!passed) {
      hwnd = FindTargetHwnd();
      if (hwnd != nullptr && IsWindowVisible(hwnd)) {
        ClickTitlebarClose(hwnd);
        passed = WaitTargetHiddenAlive(target.hProcess);
      }
    }

    TerminateProcess(target.hProcess, 0);
    CloseHandle(target.hThread);
    CloseHandle(target.hProcess);
    StopExistingDaemon();
    WaitForSingleObject(guard.hProcess, 8000);
    CloseHandle(guard.hThread);
    CloseHandle(guard.hProcess);
  }
  TRAYNEST_ASSERT(passed);
}
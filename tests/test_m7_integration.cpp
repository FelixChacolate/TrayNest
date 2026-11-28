#include "core/paths.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

void RegisterM7IntegrationTests() { (void)TestRegistry(); }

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

std::string RunTrayNestCliCapture(const std::wstring& args) {
  const auto exe = Exe(L"TrayNest.exe");
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES;
  HANDLE readPipe = nullptr;
  HANDLE writePipe = nullptr;
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  CreatePipe(&readPipe, &writePipe, &sa, 0);
  SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
  si.hStdOutput = writePipe;
  si.hStdError = writePipe;
  std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
    CloseHandle(readPipe);
    CloseHandle(writePipe);
    return {};
  }
  CloseHandle(writePipe);
  std::string out;
  char chunk[256];
  DWORD read = 0;
  while (ReadFile(readPipe, chunk, sizeof(chunk), &read, nullptr) && read > 0) {
    out.append(chunk, chunk + read);
  }
  CloseHandle(readPipe);
  WaitForSingleObject(pi.hProcess, 10000);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return out;
}

HWND FindTargetWindow() {
  return FindWindowW(L"TrayNestTestTargetClass", L"TrayNest Test Target");
}

void KillStrayTestTargets() {
  for (int i = 0; i < 20; ++i) {
    HWND hwnd = FindTargetWindow();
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
    Sleep(150);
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

void ClickClose(HWND hwnd, bool withShift) {
  POINT click{};
  TRAYNEST_ASSERT(FindCloseClickPoint(hwnd, &click));
  SetForegroundWindow(hwnd);
  Sleep(150);
  INPUT ins[4]{};
  int n = 0;
  if (withShift) {
    ins[n].type = INPUT_KEYBOARD;
    ins[n++].ki.wVk = VK_SHIFT;
  }
  SetCursorPos(click.x, click.y);
  ins[n].type = INPUT_MOUSE;
  ins[n].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
  ins[n + 1].type = INPUT_MOUSE;
  ins[n + 1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
  n += 2;
  if (withShift) {
    ins[n].type = INPUT_KEYBOARD;
    ins[n].ki.wVk = VK_SHIFT;
    ins[n].ki.dwFlags = KEYEVENTF_KEYUP;
    ++n;
  }
  SendInput(static_cast<UINT>(n), ins, sizeof(INPUT));
}

}  // namespace

TRAYNEST_TEST(M7ShiftCloseAllowsRealExit) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(4000);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  HWND hwnd = nullptr;
  for (int i = 0; i < 40; ++i) {
    hwnd = FindTargetWindow();
    if (hwnd != nullptr) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(hwnd != nullptr);

  SetForegroundWindow(hwnd);
  INPUT shiftDown{};
  shiftDown.type = INPUT_KEYBOARD;
  shiftDown.ki.wVk = VK_SHIFT;
  SendInput(1, &shiftDown, sizeof(INPUT));
  ClickClose(hwnd, false);
  Sleep(1200);
  INPUT shiftUp{};
  shiftUp.type = INPUT_KEYBOARD;
  shiftUp.ki.wVk = VK_SHIFT;
  shiftUp.ki.dwFlags = KEYEVENTF_KEYUP;
  SendInput(1, &shiftUp, sizeof(INPUT));
  Sleep(400);

  DWORD code = STILL_ACTIVE;
  GetExitCodeProcess(target.hProcess, &code);
  TRAYNEST_ASSERT(code != STILL_ACTIVE);

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
}

TRAYNEST_TEST(M7MaximizedHideRestoreKeepsZoom) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(2500);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  HWND hwnd = nullptr;
  for (int i = 0; i < 40; ++i) {
    hwnd = FindTargetWindow();
    if (hwnd != nullptr) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(hwnd != nullptr);
  ShowWindow(hwnd, SW_MAXIMIZE);
  Sleep(400);
  ShowWindow(hwnd, SW_MINIMIZE);
  for (int i = 0; i < 60; ++i) {
    Sleep(100);
    if (!IsWindowVisible(hwnd)) {
      break;
    }
  }
  TRAYNEST_ASSERT(!IsWindowVisible(hwnd));

  RunTrayNestCli(L"--toggle TrayNestTestTarget.exe");
  bool zoomed = false;
  for (int i = 0; i < 30; ++i) {
    Sleep(100);
    hwnd = FindTargetWindow();
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    const BOOL gotWp = hwnd != nullptr && GetWindowPlacement(hwnd, &wp);
    if (hwnd != nullptr && IsWindowVisible(hwnd) &&
        (IsZoomed(hwnd) != FALSE || (gotWp && wp.showCmd == SW_SHOWMAXIMIZED))) {
      zoomed = true;
      break;
    }
  }
  TRAYNEST_ASSERT(hwnd != nullptr);
  TRAYNEST_ASSERT(zoomed);

  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M7BossKeyHidesAndRestores) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(2500);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(400);
  HWND hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);
  TRAYNEST_ASSERT(IsWindowVisible(hwnd));
  SetForegroundWindow(hwnd);
  Sleep(200);

  INPUT keys[6]{};
  keys[0].type = INPUT_KEYBOARD;
  keys[0].ki.wVk = VK_CONTROL;
  keys[1].type = INPUT_KEYBOARD;
  keys[1].ki.wVk = VK_MENU;
  keys[2].type = INPUT_KEYBOARD;
  keys[2].ki.wVk = 'Z';
  keys[3].type = INPUT_KEYBOARD;
  keys[3].ki.wVk = 'Z';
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
    Sleep(150);
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && !IsWindowVisible(hwnd)) {
      hidden = true;
      break;
    }
  }
  TRAYNEST_ASSERT(hidden);

  SetForegroundWindow(hwnd);
  Sleep(200);
  SendInput(6, keys, sizeof(INPUT));
  bool visible = false;
  for (int i = 0; i < 50; ++i) {
    Sleep(150);
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && IsWindowVisible(hwnd)) {
      visible = true;
      break;
    }
  }
  TRAYNEST_ASSERT(visible);

  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M7ForceExitTargetClosesProcess) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(4000);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(800);
  HWND hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);
  RunTrayNestCli(L"--simulate-close");
  bool hidden = false;
  for (int i = 0; i < 60; ++i) {
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && !IsWindowVisible(hwnd)) {
      hidden = true;
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(hidden);
  RunTrayNestCli(L"--force-exit-target");
  bool exited = false;
  for (int i = 0; i < 40; ++i) {
    DWORD code = STILL_ACTIVE;
    GetExitCodeProcess(target.hProcess, &code);
    if (code != STILL_ACTIVE) {
      exited = true;
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(exited);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M7FullChainSmoke) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(3500);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  HWND hwnd = nullptr;
  for (int i = 0; i < 40; ++i) {
    hwnd = FindTargetWindow();
    if (hwnd != nullptr) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(hwnd != nullptr);

  ShowWindow(hwnd, SW_MINIMIZE);
  for (int i = 0; i < 60; ++i) {
    Sleep(100);
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && !IsWindowVisible(hwnd)) {
      break;
    }
  }
  TRAYNEST_ASSERT(hwnd != nullptr);
  TRAYNEST_ASSERT(!IsWindowVisible(hwnd));

  RunTrayNestCli(L"--toggle TrayNestTestTarget.exe");
  for (int i = 0; i < 30; ++i) {
    Sleep(100);
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && IsWindowVisible(hwnd)) {
      break;
    }
  }
  TRAYNEST_ASSERT(hwnd != nullptr);
  TRAYNEST_ASSERT(IsWindowVisible(hwnd));

  RunTrayNestCli(L"--simulate-close");
  for (int i = 0; i < 50; ++i) {
    Sleep(100);
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && !IsWindowVisible(hwnd)) {
      break;
    }
  }
  TRAYNEST_ASSERT(!IsWindowVisible(hwnd));

  INPUT keys[6]{};
  keys[0].type = INPUT_KEYBOARD;
  keys[0].ki.wVk = VK_CONTROL;
  keys[1].type = INPUT_KEYBOARD;
  keys[1].ki.wVk = VK_MENU;
  keys[2].type = INPUT_KEYBOARD;
  keys[2].ki.wVk = 'Z';
  keys[3].type = INPUT_KEYBOARD;
  keys[3].ki.wVk = 'Z';
  keys[3].ki.dwFlags = KEYEVENTF_KEYUP;
  keys[4].type = INPUT_KEYBOARD;
  keys[4].ki.wVk = VK_MENU;
  keys[4].ki.dwFlags = KEYEVENTF_KEYUP;
  keys[5].type = INPUT_KEYBOARD;
  keys[5].ki.wVk = VK_CONTROL;
  keys[5].ki.dwFlags = KEYEVENTF_KEYUP;
  SendInput(6, keys, sizeof(INPUT));
  Sleep(500);
  SendInput(6, keys, sizeof(INPUT));
  for (int i = 0; i < 30; ++i) {
    Sleep(100);
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && IsWindowVisible(hwnd)) {
      break;
    }
  }
  TRAYNEST_ASSERT(IsWindowVisible(hwnd));

  SetForegroundWindow(hwnd);
  Sleep(2000);
  DWORD oldPid = 0;
  hwnd = FindTargetWindow();
  if (hwnd != nullptr) {
    GetWindowThreadProcessId(hwnd, &oldPid);
  }
  if (hwnd != nullptr && oldPid != 0) {
    HANDLE proc = OpenProcess(PROCESS_TERMINATE, FALSE, oldPid);
    if (proc != nullptr) {
      TerminateProcess(proc, 1);
      CloseHandle(proc);
    }
    for (int i = 0; i < 30; ++i) {
      Sleep(100);
      HANDLE alive = OpenProcess(SYNCHRONIZE, FALSE, oldPid);
      if (alive == nullptr) {
        break;
      }
      CloseHandle(alive);
    }
    bool relaunched = false;
    for (int i = 0; i < 50; ++i) {
      Sleep(250);
      hwnd = FindTargetWindow();
      if (hwnd == nullptr) {
        continue;
      }
      DWORD npid = 0;
      GetWindowThreadProcessId(hwnd, &npid);
      if (npid == 0 || npid == oldPid) {
        continue;
      }
      HANDLE next = OpenProcess(SYNCHRONIZE, FALSE, npid);
      if (next != nullptr) {
        CloseHandle(next);
        relaunched = true;
        break;
      }
    }
    TRAYNEST_ASSERT(relaunched);
  }

  RunTrayNestCli(L"--exit");
  Sleep(600);
  hwnd = FindTargetWindow();
  if (hwnd != nullptr) {
    TRAYNEST_ASSERT(IsWindowVisible(hwnd));
  }

  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  hwnd = FindTargetWindow();
  if (hwnd != nullptr) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    HANDLE proc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (proc != nullptr) {
      TerminateProcess(proc, 0);
      CloseHandle(proc);
    }
  }
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M7DaemonCrashRetracksHiddenWindow) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(4000);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(800);
  HWND hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);
  RunTrayNestCli(L"--simulate-close");
  for (int i = 0; i < 60; ++i) {
    hwnd = FindTargetWindow();
    if (hwnd != nullptr && !IsWindowVisible(hwnd)) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(hwnd != nullptr);
  TRAYNEST_ASSERT(!IsWindowVisible(hwnd));

  TerminateProcess(guard.hProcess, 1);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
  Sleep(800);

  PROCESS_INFORMATION guard2{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard2));
  Sleep(4500);
  hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);
  TRAYNEST_ASSERT(!IsWindowVisible(hwnd));

  const std::string status = RunTrayNestCliCapture(L"--status");
  TRAYNEST_ASSERT(status.find("TrayNestTestTarget.exe") != std::string::npos);

  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  StopExistingDaemon();
  WaitForSingleObject(guard2.hProcess, 8000);
  CloseHandle(guard2.hThread);
  CloseHandle(guard2.hProcess);
}
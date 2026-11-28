#include "core/paths.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <vector>

void RegisterM4DragAwayTests() { (void)TestRegistry(); }

namespace {

std::filesystem::path Exe(const wchar_t* n) { return std::filesystem::path(L"build") / n; }

bool FindCloseClickPoint(HWND hwnd, POINT* out) {
  RECT rc{};
  if (!GetWindowRect(hwnd, &rc)) {
    return false;
  }
  out->x = rc.right - 20;
  out->y = rc.top + 15;
  return true;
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

TRAYNEST_TEST(M4CloseDragAwayCancelsHide) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(4000);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(800);
  HWND hwnd = FindTarget();
  TRAYNEST_ASSERT(hwnd != nullptr);

  POINT closePt{};
  TRAYNEST_ASSERT(FindCloseClickPoint(hwnd, &closePt));
  RECT center{};
  TRAYNEST_ASSERT(GetWindowRect(hwnd, &center));
  POINT away{(center.left + center.right) / 2, (center.top + center.bottom) / 2};

  SetForegroundWindow(hwnd);
  Sleep(200);
  SetCursorPos(closePt.x, closePt.y);
  INPUT down{};
  down.type = INPUT_MOUSE;
  down.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
  SendInput(1, &down, sizeof(INPUT));
  Sleep(80);
  SetCursorPos(away.x, away.y);
  Sleep(80);
  INPUT up{};
  up.type = INPUT_MOUSE;
  up.mi.dwFlags = MOUSEEVENTF_LEFTUP;
  SendInput(1, &up, sizeof(INPUT));
  Sleep(600);

  hwnd = FindTarget();
  TRAYNEST_ASSERT(hwnd != nullptr);
  TRAYNEST_ASSERT(IsWindowVisible(hwnd));

  DWORD code = STILL_ACTIVE;
  GetExitCodeProcess(target.hProcess, &code);
  TRAYNEST_ASSERT(code == STILL_ACTIVE);

  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
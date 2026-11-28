#include "core/paths.hpp"
#include "test_macros.hpp"

#include "core/json.hpp"
#include "core/tray_slot.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

void RegisterM3IntegrationTests() { (void)TestRegistry(); }

namespace {

std::filesystem::path ExePath(const wchar_t* name) {
  return std::filesystem::path(L"build") / name;
}

bool Spawn(const std::filesystem::path& exe, const std::wstring& args, PROCESS_INFORMATION* pi) {
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  return CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si,
                        pi) != FALSE;
}

std::string RunTrayNestCli(const std::wstring& args) {
  PROCESS_INFORMATION pi{};
  const auto exe = ExePath(L"TrayNest.exe");
  if (!Spawn(exe, args, &pi)) {
    return {};
  }
  WaitForSingleObject(pi.hProcess, 10000);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return "ok";
}

HWND FindTargetWindow() {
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

TRAYNEST_TEST(M3MinimizeInterceptAndStatus) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(ExePath(L"TrayNest.exe"), L"--silent", &guard));

  Sleep(800);

  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(ExePath(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(400);

  HWND hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);
  ShowWindow(hwnd, SW_MAXIMIZE);
  ShowWindow(hwnd, SW_MINIMIZE);
  Sleep(600);

  TRAYNEST_ASSERT(!IsWindowVisible(hwnd));

  const auto exe = ExePath(L"TrayNest.exe");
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

  std::wstring cmd = L"\"" + exe.wstring() + L"\" --status";
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  PROCESS_INFORMATION statPi{};
  TRAYNEST_ASSERT(CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si,
                          &statPi));
  CloseHandle(writePipe);
  std::string jsonText;
  char chunk[256];
  DWORD read = 0;
  while (ReadFile(readPipe, chunk, sizeof(chunk), &read, nullptr) && read > 0) {
    jsonText.append(chunk, chunk + read);
  }
  CloseHandle(readPipe);
  WaitForSingleObject(statPi.hProcess, 5000);
  CloseHandle(statPi.hProcess);
  CloseHandle(statPi.hThread);

  const auto statusJson = traynest::json::Parse(jsonText);
  TRAYNEST_ASSERT(statusJson.AsObject().at("hidden").AsArray().size() >= 1);

  const HWND sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
  const UINT iconId = traynest::StableProxyUidFromRuleId("builtin-test-target#0");
  const UINT shellCallback = RegisterWindowMessageW(L"TrayNestShellNotify");
  NOTIFYICONIDENTIFIER icon{sizeof(icon), sink, iconId};
  RECT iconRect{};
  TRAYNEST_ASSERT(SUCCEEDED(Shell_NotifyIconGetRect(&icon, &iconRect)));
  const WPARAM anchor = MAKEWPARAM(iconRect.left, iconRect.top);
  const LPARAM click = MAKELPARAM(NIN_SELECT, iconId);
  TRAYNEST_ASSERT(PostMessageW(sink, shellCallback, anchor, click));
  TRAYNEST_ASSERT(PostMessageW(sink, shellCallback, anchor, click));
  Sleep(350);
  hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);
  TRAYNEST_ASSERT(IsWindowVisible(hwnd));
  TRAYNEST_ASSERT(IsZoomed(hwnd));

  RunTrayNestCli(L"--exit");
  HWND restored = nullptr;
  for (int i = 0; i < 30; ++i) {
    restored = FindTargetWindow();
    if (restored != nullptr && IsWindowVisible(restored)) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(restored != nullptr);
  TRAYNEST_ASSERT(IsWindowVisible(restored));

  if (WaitForSingleObject(guard.hProcess, 15000) != WAIT_OBJECT_0) {
    TerminateProcess(guard.hProcess, 0);
  }
  DWORD guardExit = 0;
  GetExitCodeProcess(guard.hProcess, &guardExit);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
  for (int attempt = 0; attempt < 25; ++attempt) {
    if (FindWindowW(traynest::SinkClassName().c_str(), nullptr) == nullptr) {
      break;
    }
    RunTrayNestCli(L"--exit");
    Sleep(200);
  }
  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
}

TRAYNEST_TEST(M9HiddenCountSingleAfterDoubleMinimize) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(ExePath(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(800);
  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(ExePath(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(400);
  HWND hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);
  for (int round = 0; round < 2; ++round) {
    ShowWindow(hwnd, SW_RESTORE);
    ShowWindow(hwnd, SW_MINIMIZE);
    Sleep(500);
  }
  const auto exe = ExePath(L"TrayNest.exe");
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
  std::wstring cmd = L"\"" + exe.wstring() + L"\" --status";
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  PROCESS_INFORMATION statPi{};
  TRAYNEST_ASSERT(CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr,
                                 &si, &statPi));
  CloseHandle(writePipe);
  std::string jsonText;
  char chunk[256];
  DWORD read = 0;
  while (ReadFile(readPipe, chunk, sizeof(chunk), &read, nullptr) && read > 0) {
    jsonText.append(chunk, chunk + read);
  }
  CloseHandle(readPipe);
  WaitForSingleObject(statPi.hProcess, 5000);
  CloseHandle(statPi.hProcess);
  CloseHandle(statPi.hThread);
  const auto statusJson = traynest::json::Parse(jsonText);
  TRAYNEST_ASSERT(statusJson.AsObject().at("hidden").AsArray().size() == 1);

  RunTrayNestCli(L"--exit");
  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  WaitForSingleObject(guard.hProcess, 12000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
  StopExistingDaemon();
}

TRAYNEST_TEST(M8TrayToggleTwiceAfterRestore) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(ExePath(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(800);

  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(ExePath(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(400);

  HWND hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);

  for (int round = 0; round < 2; ++round) {
    ShowWindow(hwnd, SW_RESTORE);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    Sleep(120);
    ShowWindow(hwnd, SW_MINIMIZE);
    Sleep(500);
    hwnd = FindTargetWindow();
    TRAYNEST_ASSERT(hwnd != nullptr);
    TRAYNEST_ASSERT(!IsWindowVisible(hwnd));

    RunTrayNestCli(L"--toggle TrayNestTestTarget.exe");
    Sleep(400);
    hwnd = FindTargetWindow();
    TRAYNEST_ASSERT(hwnd != nullptr);
    TRAYNEST_ASSERT(IsWindowVisible(hwnd));
  }

  RunTrayNestCli(L"--exit");
  if (WaitForSingleObject(guard.hProcess, 15000) != WAIT_OBJECT_0) {
    TerminateProcess(guard.hProcess, 0);
  }
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  StopExistingDaemon();
}
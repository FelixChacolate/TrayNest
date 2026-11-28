#include "core/paths.hpp"
#include "ipc/pipe_server.hpp"
#include "test_macros.hpp"

#include "core/json.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

void RegisterM5WatchdogTests() { (void)TestRegistry(); }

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
  Sleep(300);
}

HWND FindTargetWindow() {
  return FindWindowW(L"TrayNestTestTargetClass", L"TrayNest Test Target");
}

void SendPipeCommand(const char* cmd) {
  HANDLE pipe = CreateFileW(traynest::ipc::IpcPipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                            nullptr, OPEN_EXISTING, 0, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    return;
  }
  std::string line = std::string(cmd) + "\n";
  DWORD written = 0;
  WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
  char buf[64];
  DWORD read = 0;
  ReadFile(pipe, buf, sizeof(buf), &read, nullptr);
  CloseHandle(pipe);
}

std::string FetchStatusJson() {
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
  std::wstring cmd = L"\"" + exe.wstring() + L"\" --status";
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
    return {};
  }
  CloseHandle(writePipe);
  std::string jsonText;
  char chunk[256];
  DWORD read = 0;
  while (ReadFile(readPipe, chunk, sizeof(chunk), &read, nullptr) && read > 0) {
    jsonText.append(chunk, chunk + read);
  }
  CloseHandle(readPipe);
  WaitForSingleObject(pi.hProcess, 5000);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return jsonText;
}

}  // namespace

TRAYNEST_TEST(M5WatchdogRelaunchesTestTarget) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(2000);

  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(1000);
  HWND hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);

  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  TRAYNEST_ASSERT(pid != 0);
  TerminateProcess(target.hProcess, 1);
  WaitForSingleObject(target.hProcess, 8000);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);

  bool relaunched = false;
  for (int i = 0; i < 30; ++i) {
    Sleep(250);
    hwnd = FindTargetWindow();
    if (hwnd != nullptr) {
      DWORD npid = 0;
      GetWindowThreadProcessId(hwnd, &npid);
      if (npid != 0 && npid != pid) {
        relaunched = true;
        break;
      }
    }
  }
  TRAYNEST_ASSERT(relaunched);

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M5ShellFlashMarksActivity) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(2000);

  PROCESS_INFORMATION target{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNestTestTarget.exe"), L"", &target));
  Sleep(500);
  HWND hwnd = FindTargetWindow();
  TRAYNEST_ASSERT(hwnd != nullptr);

  SendPipeCommand("SIMULATE_FLASH");
  Sleep(400);

  const std::string status = FetchStatusJson();
  TRAYNEST_ASSERT(status.find("\"flashing\"") != std::string::npos);
  TRAYNEST_ASSERT(status.find("TrayNestTestTarget.exe") != std::string::npos);

  TerminateProcess(target.hProcess, 0);
  CloseHandle(target.hThread);
  CloseHandle(target.hProcess);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
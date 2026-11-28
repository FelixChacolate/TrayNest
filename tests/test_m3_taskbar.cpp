#include "core/paths.hpp"
#include "ipc/pipe_server.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <cstring>
#include <vector>

void RegisterM3TaskbarTests() { (void)TestRegistry(); }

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

std::string FetchStatusViaPipe() {
  HANDLE pipe = CreateFileW(traynest::ipc::IpcPipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                            nullptr, OPEN_EXISTING, 0, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    return {};
  }
  const char* line = "STATUS\n";
  DWORD written = 0;
  WriteFile(pipe, line, static_cast<DWORD>(strlen(line)), &written, nullptr);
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
  Sleep(400);
}

}  // namespace

TRAYNEST_TEST(M3SimulateTaskbarCreatedKeepsDaemonAlive) {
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
  Sleep(3500);
  std::string before;
  for (int i = 0; i < 80; ++i) {
    Sleep(200);
    before = FetchStatusViaPipe();
    if (before.find("\"rules\"") != std::string::npos) {
      break;
    }
    before = FetchStatusJson();
    if (before.find("\"rules\"") != std::string::npos) {
      break;
    }
  }
  TRAYNEST_ASSERT(before.find("\"rules\"") != std::string::npos);

  SendPipeCommand("SIMULATE_TASKBAR_CREATED");
  Sleep(500);
  TRAYNEST_ASSERT(FindWindowW(traynest::SinkClassName().c_str(), nullptr) != nullptr);
  std::string after = FetchStatusViaPipe();
  if (after.find("\"rules\"") == std::string::npos) {
    after = FetchStatusJson();
  }
  TRAYNEST_ASSERT(after.find("\"rules\"") != std::string::npos);

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
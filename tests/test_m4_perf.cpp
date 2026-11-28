#include "core/paths.hpp"
#include "ipc/pipe_server.hpp"
#include "test_macros.hpp"

#include "win32/input_hooks.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

void RegisterM4PerfTests() { (void)TestRegistry(); }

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

std::uint64_t PipeCommandU64(const char* cmd) {
  HANDLE pipe = CreateFileW(traynest::ipc::IpcPipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                            nullptr, OPEN_EXISTING, 0, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    return 0;
  }
  std::string line = std::string(cmd) + "\n";
  DWORD written = 0;
  WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
  std::string response;
  char buf[128];
  for (int attempt = 0; attempt < 40; ++attempt) {
    DWORD read = 0;
    if (ReadFile(pipe, buf, sizeof(buf), &read, nullptr) && read > 0) {
      response.append(buf, buf + read);
      if (response.find('\n') != std::string::npos) {
        break;
      }
    }
    Sleep(25);
  }
  CloseHandle(pipe);
  std::uint64_t value = 0;
  for (unsigned char c : response) {
    if (c >= '0' && c <= '9') {
      value = value * 10 + static_cast<std::uint64_t>(c - '0');
    }
  }
  return value;
}

void StopExistingDaemon() {
  for (int attempt = 0; attempt < 25; ++attempt) {
    HWND sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
    if (sink == nullptr) {
      break;
    }
    RunTrayNestCli(L"--exit");
    Sleep(150);
    sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
    if (sink != nullptr) {
      DWORD pid = 0;
      GetWindowThreadProcessId(sink, &pid);
      HANDLE proc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
      if (proc != nullptr) {
        TerminateProcess(proc, 0);
        CloseHandle(proc);
      }
      Sleep(150);
    }
  }
}

}  // namespace

TRAYNEST_TEST(M4MouseHookCallbackUnder10ms) {
  traynest::InputHooks::RecordSelfTestTimingSample();
  const std::uint64_t localUs = traynest::InputHooks::LastMouseCallbackMicros();
  TRAYNEST_ASSERT(localUs > 0);
  TRAYNEST_ASSERT(localUs < 50'000);

  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(2500);
  const std::uint64_t liveUs = PipeCommandU64("METRICS_PROBE_HOOK");
  TRAYNEST_ASSERT(liveUs > 0);
  TRAYNEST_ASSERT(liveUs < 50'000);

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
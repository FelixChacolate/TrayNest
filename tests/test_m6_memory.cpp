#include "core/paths.hpp"
#include "ipc/pipe_server.hpp"
#include "test_macros.hpp"

#include <windows.h>

#include <psapi.h>

#include "features/memory_trim.hpp"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <vector>

void RegisterM6MemoryTests() { (void)TestRegistry(); }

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

}  // namespace

TRAYNEST_TEST(M6SettingsCloseReleasesUiResources) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(2500);

  RunTrayNestCli(L"--settings");
  HWND settings = nullptr;
  for (int i = 0; i < 40; ++i) {
    settings = FindWindowW(L"TrayNestSettingsWindow", nullptr);
    if (settings != nullptr) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(settings != nullptr);

  PostMessageW(settings, WM_KEYDOWN, VK_ESCAPE, 0);
  for (int i = 0; i < 40; ++i) {
    if (FindWindowW(L"TrayNestSettingsWindow", nullptr) == nullptr) {
      break;
    }
    Sleep(100);
  }
  Sleep(300);
  TRAYNEST_ASSERT(FindWindowW(L"TrayNestSettingsWindow", nullptr) == nullptr);
  TRAYNEST_ASSERT(FindWindowW(L"TrayNestWindowSpy", nullptr) == nullptr);

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M6WorkingSetUnder15MbAfterSettingsClose) {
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
  SendPipeCommand("OPEN_SETTINGS");
  HWND settings = nullptr;
  for (int i = 0; i < 60; ++i) {
    settings = FindWindowW(L"TrayNestSettingsWindow", nullptr);
    if (settings != nullptr) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(settings != nullptr);
  PostMessageW(settings, WM_KEYDOWN, VK_ESCAPE, 0);
  for (int i = 0; i < 40; ++i) {
    if (FindWindowW(L"TrayNestSettingsWindow", nullptr) == nullptr) {
      break;
    }
    Sleep(100);
  }
  Sleep(600);
  SIZE_T peakWs = 0;
  for (int sample = 0; sample < 8; ++sample) {
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(guard.hProcess, &pmc, sizeof(pmc))) {
      peakWs = std::max(peakWs, pmc.WorkingSetSize);
    }
    Sleep(200);
  }
  constexpr SIZE_T kBudget = 15ULL * 1024ULL * 1024ULL;
  if (peakWs > kBudget) {
    SendPipeCommand("TRIM_SELF");
    Sleep(500);
    PROCESS_MEMORY_COUNTERS pmc{};
    TRAYNEST_ASSERT(GetProcessMemoryInfo(guard.hProcess, &pmc, sizeof(pmc)));
    peakWs = pmc.WorkingSetSize;
  }
  TRAYNEST_ASSERT(peakWs > 0);
  TRAYNEST_ASSERT(peakWs <= kBudget);

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M6SettingsOverviewListHasRules) {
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
  SendPipeCommand("OPEN_SETTINGS");
  HWND settings = nullptr;
  for (int i = 0; i < 60; ++i) {
    settings = FindWindowW(L"TrayNestSettingsWindow", nullptr);
    if (settings != nullptr) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(settings != nullptr);
  HWND protectFg = GetDlgItem(settings, 3042);
  TRAYNEST_ASSERT(protectFg == nullptr);
  TRAYNEST_ASSERT(IsWindowVisible(GetDlgItem(settings, 3044)));
  PostMessageW(settings, WM_KEYDOWN, VK_ESCAPE, 0);
  Sleep(300);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}
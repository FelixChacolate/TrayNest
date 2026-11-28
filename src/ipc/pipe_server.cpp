#include "ipc/pipe_server.hpp"

#include "core/raii.hpp"
#include "core/strings.hpp"
#include "core/win32_messages.hpp"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

namespace traynest::ipc {
namespace {

std::atomic<bool> g_serverRunning{false};
std::thread g_serverThread;
HWND g_mainHwnd = nullptr;
std::function<std::string(std::string_view)> g_handler;
UniqueHandle g_stopEvent;
struct PendingRequest {
  std::string input;
  std::string response;
  UniqueHandle completed;
};
std::mutex g_requestMutex;
std::shared_ptr<PendingRequest> g_pending;

std::wstring CommandToWire(CliCommand cmd) {
  switch (cmd) {
    case CliCommand::OpenSettings:
      return L"OPEN_SETTINGS";
    case CliCommand::Silent:
      return L"SILENT";
    case CliCommand::QuickSwitcher:
      return L"QUICK";
    case CliCommand::SimulateClose:
      return L"SIMULATE_CLOSE";
    case CliCommand::ForceExitTarget:
      return L"FORCE_EXIT_TARGET";
    case CliCommand::ImportAhkPreset:
      return L"IMPORT_FILE";
    case CliCommand::Toggle:
      return L"TOGGLE";
    case CliCommand::HideAll:
      return L"HIDE_ALL";
    case CliCommand::RestoreAll:
      return L"RESTORE_ALL";
    case CliCommand::Status:
      return L"STATUS";
    case CliCommand::Exit:
      return L"EXIT";
    case CliCommand::Portable:
      return L"PORTABLE";
    default:
      return L"";
  }
}

std::string WideLineToUtf8(std::wstring_view line) { return WideToUtf8(line); }

void ServerThreadMain() {
  while (g_serverRunning.load()) {
    HANDLE pipe =
        CreateNamedPipeW(IpcPipeName().c_str(), PIPE_ACCESS_DUPLEX,
                         PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
                         4096, 4096, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
      Sleep(200);
      continue;
    }

    const BOOL connected = ConnectNamedPipe(pipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
    if (!connected) {
      CloseHandle(pipe);
      continue;
    }

    std::string request;
    char buf[512];
    DWORD read = 0;
    while (g_serverRunning.load() && request.size() < 131072 &&
           ReadFile(pipe, buf, sizeof(buf), &read, nullptr) && read > 0) {
      request.append(buf, buf + read);
      if (request.find('\n') != std::string::npos) {
        break;
      }
    }

    std::string response = "ERR invalid request\n";
    bool exitAfterReply = false;
    if (g_serverRunning.load() && request.find('\n') != std::string::npos) {
      auto pending = std::make_shared<PendingRequest>();
      pending->input = std::move(request);
      pending->completed = MakeUniqueHandle(CreateEventW(nullptr, FALSE, FALSE, nullptr));
      bool posted = false;
      {
        std::lock_guard lock(g_requestMutex);
        g_pending = pending;
        posted = pending->completed && PostMessageW(g_mainHwnd, WM_TRAYNEST_PIPE_IPC, 0, 0);
      }
      HANDLE events[] = {g_stopEvent.get(), pending->completed.get()};
      if (posted && WaitForMultipleObjects(2, events, FALSE, 5000) == WAIT_OBJECT_0 + 1) {
        response = std::move(pending->response);
        exitAfterReply = response == "OK" &&
                         (pending->input == "EXIT\n" || pending->input == "EXIT\r\n");
      } else {
        response = "ERR daemon busy\n";
      }
      {
        std::lock_guard lock(g_requestMutex);
        if (g_pending == pending) {
          g_pending.reset();
        }
      }
    }
    if (response.empty() || response.back() != '\n') {
      response.push_back('\n');
    }

    if (g_serverRunning.load()) {
      DWORD written = 0;
      WriteFile(pipe, response.data(), static_cast<DWORD>(response.size()), &written, nullptr);
      if (g_serverRunning.load()) {
        FlushFileBuffers(pipe);
      }
    }
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    if (exitAfterReply) {
      PostMessageW(g_mainHwnd, WM_CLOSE, 0, 0);
      break;
    }
  }
}

}  // namespace

ParsedCli ParseCli(int argc, wchar_t** argv) {
  ParsedCli out;
  if (argc <= 1) {
    return out;
  }
  for (int i = 1; i < argc; ++i) {
    const std::wstring arg = argv[i];
    std::wstring lower = arg;
    for (wchar_t& c : lower) {
      if (c >= L'A' && c <= L'Z') {
        c = static_cast<wchar_t>(c - L'A' + L'a');
      }
    }
    if (lower == L"--silent") {
      out.command = CliCommand::Silent;
    } else if (lower == L"--settings") {
      out.command = CliCommand::OpenSettings;
    } else if (lower == L"--quick") {
      out.command = CliCommand::QuickSwitcher;
    } else if (lower == L"--toggle") {
      out.command = CliCommand::Toggle;
      if (i + 1 < argc) {
        out.toggleTarget = WideToUtf8(argv[++i]);
      }
    } else if (lower == L"--hide-all") {
      out.command = CliCommand::HideAll;
    } else if (lower == L"--restore-all") {
      out.command = CliCommand::RestoreAll;
    } else if (lower == L"--status") {
      out.command = CliCommand::Status;
    } else if (lower == L"--simulate-close") {
      out.command = CliCommand::SimulateClose;
    } else if (lower == L"--force-exit-target") {
      out.command = CliCommand::ForceExitTarget;
    } else if ((lower == L"--import-ahk" || lower == L"--import") && i + 1 < argc) {
      std::error_code ec;
      const auto path = std::filesystem::absolute(argv[++i], ec);
      if (!ec) {
        out.command = CliCommand::ImportAhkPreset;
        out.importPath = WideToUtf8(path.native());
      }
    } else if (lower == L"--exit") {
      out.command = CliCommand::Exit;
    } else if (lower == L"--portable") {
      out.forcePortable = true;
      out.command = CliCommand::Portable;
    }
  }
  return out;
}

bool SendCommandToRunningInstance(const ParsedCli& cli, std::string* response) {
  std::wstring wire = CommandToWire(cli.command);
  if (wire.empty()) {
    return false;
  }
  if (cli.command == CliCommand::Toggle && !cli.toggleTarget.empty()) {
    wire += L" ";
    wire += Utf8ToWide(cli.toggleTarget);
  }

  if (cli.command == CliCommand::ImportAhkPreset && !cli.importPath.empty()) {
    wire += L" " + Utf8ToWide(cli.importPath);
  }

  const std::wstring path = IpcPipeName();
  HANDLE pipe = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                            0, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    return false;
  }

  const std::string utf8 = WideLineToUtf8(wire) + "\n";
  DWORD written = 0;
  if (!WriteFile(pipe, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr)) {
    CloseHandle(pipe);
    return false;
  }

  std::string out;
  char buf[1024];
  DWORD read = 0;
  while (ReadFile(pipe, buf, sizeof(buf) - 1, &read, nullptr) && read > 0) {
    out.append(buf, buf + read);
    if (out.find('\n') != std::string::npos) {
      break;
    }
  }
  CloseHandle(pipe);
  if (response != nullptr) {
    *response = out;
  }
  return !out.empty();
}

bool StartPipeServer(HWND mainHwnd,
                     std::function<std::string(std::string_view request)> handler) {
  if (g_serverRunning.exchange(true)) {
    return true;
  }
  g_stopEvent = MakeUniqueHandle(CreateEventW(nullptr, TRUE, FALSE, nullptr));
  if (!g_stopEvent) {
    g_serverRunning = false;
    return false;
  }
  g_mainHwnd = mainHwnd;
  g_handler = std::move(handler);
  g_serverThread = std::thread(ServerThreadMain);
  return true;
}

void DispatchPendingPipeRequest() {
  std::shared_ptr<PendingRequest> pending;
  {
    std::lock_guard lock(g_requestMutex);
    pending = std::exchange(g_pending, nullptr);
  }
  if (pending && g_handler) {
    pending->response = g_handler(pending->input);
    SetEvent(pending->completed.get());
  }
}

void StopPipeServer() {
  if (!g_serverRunning.exchange(false)) {
    return;
  }
  SetEvent(g_stopEvent.get());
  if (g_serverThread.joinable()) {
    const HANDLE thread = g_serverThread.native_handle();
    // Cancel a synchronous pipe read, connect or flush, including one entering during shutdown.
    while (WaitForSingleObject(thread, 25) == WAIT_TIMEOUT) {
      CancelSynchronousIo(thread);
    }
    g_serverThread.join();
  }
  g_handler = {};
  g_stopEvent.reset();
}

}  // namespace traynest::ipc
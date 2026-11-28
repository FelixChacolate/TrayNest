#pragma once

#include "core/paths.hpp"

#include <windows.h>

#include <functional>
#include <string>
#include <string_view>

namespace traynest::ipc {

inline std::wstring IpcPipeName() {
  return L"\\\\.\\pipe\\TrayNest_IPC_v1" + InstanceNamespaceSuffix();
}

enum class CliCommand {
  None,
  OpenSettings,
  Silent,
  QuickSwitcher,
  Toggle,
  HideAll,
  RestoreAll,
  Status,
  Exit,
  Portable,
  SimulateClose,
  ForceExitTarget,
  ImportAhkPreset,
};

struct ParsedCli {
  CliCommand command = CliCommand::None;
  std::string toggleTarget;
  std::string importPath;
  bool forcePortable = false;
};

ParsedCli ParseCli(int argc, wchar_t** argv);
bool SendCommandToRunningInstance(const ParsedCli& cli, std::string* response);
bool StartPipeServer(HWND mainHwnd,
                       std::function<std::string(std::string_view request)> handler);
void DispatchPendingPipeRequest();
void StopPipeServer();

}  // namespace traynest::ipc
#pragma once

#include <string>

namespace traynest {

bool SetLaunchAtStartup(bool enabled, const std::wstring& exePath, const wchar_t* name = L"TrayNest");
bool SyncElevatedStartupTask(bool enabled, const std::wstring& exePath);

}  // namespace traynest
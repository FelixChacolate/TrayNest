#pragma once

#include <string>
#include <windows.h>

namespace traynest {

bool ShouldManageWindowOnDesktop(HWND hwnd, const std::string& virtualDesktopMode);

}  // namespace traynest
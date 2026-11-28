#pragma once

#include <windows.h>

namespace traynest {

bool TryTrimProcessWorkingSet(HWND hwnd);
bool TrimCurrentProcessWorkingSet();

}  // namespace traynest
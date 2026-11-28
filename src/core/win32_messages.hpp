#pragma once

#include <windows.h>

namespace traynest {

constexpr UINT WM_TRAYNEST_SIMULATE_TASKBAR = WM_APP + 77;
constexpr UINT WM_TRAYNEST_PIPE_IPC = WM_APP + 120;
constexpr UINT WM_TRAYNEST_INTERCEPT = WM_APP + 122;
constexpr UINT WM_TRAYNEST_BOSS = WM_APP + 123;
constexpr UINT WM_TRAYNEST_ALTF4 = WM_APP + 124;

}  // namespace traynest
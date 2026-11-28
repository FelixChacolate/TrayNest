#include "test_macros.hpp"

#include "ui/hotkey_recorder.hpp"

#include <functional>
#include <stdexcept>
#include <vector>

#include <windows.h>

void RegisterM6HotkeyTests() { (void)TestRegistry(); }

TRAYNEST_TEST(M6HotkeyRecorderBuildsDisplay) {
  INPUT down[2]{};
  down[0].type = INPUT_KEYBOARD;
  down[0].ki.wVk = VK_CONTROL;
  down[1].type = INPUT_KEYBOARD;
  down[1].ki.wVk = VK_MENU;
  SendInput(2, down, sizeof(INPUT));
  Sleep(80);

  const traynest::ui::RecordedHotkey hk = traynest::ui::HotkeyFromLastMessage('Z');

  INPUT up[2]{};
  up[0].type = INPUT_KEYBOARD;
  up[0].ki.wVk = VK_MENU;
  up[0].ki.dwFlags = KEYEVENTF_KEYUP;
  up[1].type = INPUT_KEYBOARD;
  up[1].ki.wVk = VK_CONTROL;
  up[1].ki.dwFlags = KEYEVENTF_KEYUP;
  SendInput(2, up, sizeof(INPUT));
  TRAYNEST_ASSERT(hk.vk == 'Z');
  TRAYNEST_ASSERT(hk.ctrl);
  TRAYNEST_ASSERT(hk.alt);
  TRAYNEST_ASSERT(hk.display.find(L"Ctrl+") != std::wstring::npos);
  TRAYNEST_ASSERT(hk.display.find(L"Z") != std::wstring::npos);
}
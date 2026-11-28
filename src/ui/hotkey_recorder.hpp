#pragma once

#include <string>
#include <windows.h>

namespace traynest::ui {

struct RecordedHotkey {
  int vk = 0;
  bool ctrl = false;
  bool alt = false;
  bool shift = false;
  bool win = false;
  std::wstring display;
};

RecordedHotkey HotkeyFromLastMessage(WPARAM vk);

}  // namespace traynest::ui
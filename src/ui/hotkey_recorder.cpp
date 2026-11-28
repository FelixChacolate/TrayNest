#include "ui/hotkey_recorder.hpp"

namespace traynest::ui {

RecordedHotkey HotkeyFromLastMessage(WPARAM vk) {
  RecordedHotkey out;
  out.vk = static_cast<int>(vk);
  out.ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
  out.alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
  out.shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
  out.win = (GetAsyncKeyState(VK_LWIN) & 0x8000) != 0 || (GetAsyncKeyState(VK_RWIN) & 0x8000) != 0;
  std::wstring d;
  if (out.ctrl) {
    d += L"Ctrl+";
  }
  if (out.alt) {
    d += L"Alt+";
  }
  if (out.shift) {
    d += L"Shift+";
  }
  if (out.win) {
    d += L"Win+";
  }
  wchar_t ch[8]{};
  if (out.vk >= 'A' && out.vk <= 'Z') {
    swprintf_s(ch, L"%c", static_cast<wchar_t>(out.vk));
    d += ch;
  } else if (out.vk >= VK_F1 && out.vk <= VK_F12) {
    swprintf_s(ch, L"F%d", static_cast<int>(out.vk - VK_F1 + 1));
    d += ch;
  } else {
    swprintf_s(ch, L"VK%d", out.vk);
    d += ch;
  }
  out.display = d;
  return out;
}

}  // namespace traynest::ui
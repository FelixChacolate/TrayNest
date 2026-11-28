#include "win32/win_event_watcher.hpp"

namespace traynest {

WinEventWatcher* WinEventWatcher::active_ = nullptr;

WinEventWatcher::WinEventWatcher(Handler handler) : handler_(std::move(handler)) {}
WinEventWatcher::~WinEventWatcher() { Stop(); }

void CALLBACK WinEventWatcher::HookProc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject,
                                        LONG idChild, DWORD, DWORD) {
  if (active_ == nullptr || !active_->handler_) {
    return;
  }
  if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF) {
    return;
  }
  active_->handler_(hwnd, event);
}

bool WinEventWatcher::Start() {
  active_ = this;
  hookMinimize_ = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZESTART, nullptr,
                                  HookProc, 0, 0,
                                  WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  return hookMinimize_ != nullptr;
}

void WinEventWatcher::Stop() {
  if (hookMinimize_ != nullptr) {
    UnhookWinEvent(hookMinimize_);
    hookMinimize_ = nullptr;
  }
  if (active_ == this) {
    active_ = nullptr;
  }
}

}  // namespace traynest
#pragma once

#include <windows.h>

#include <functional>

namespace traynest {

class WinEventWatcher {
 public:
  using Handler = std::function<void(HWND, DWORD event)>;

  explicit WinEventWatcher(Handler handler);
  ~WinEventWatcher();

  bool Start();
  void Stop();

 private:
  static void CALLBACK HookProc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject,
                                LONG idChild, DWORD, DWORD);

  static WinEventWatcher* active_;

  Handler handler_;
  HWINEVENTHOOK hookMinimize_ = nullptr;
};

}  // namespace traynest
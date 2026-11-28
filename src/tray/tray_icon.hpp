#pragma once

#include <windows.h>
#include <shellapi.h>

#include <guiddef.h>
#include <string>

namespace traynest::tray {

enum class TrayIconMode { HwndUid, Guid };

class TrayIcon {
 public:
  TrayIcon() = default;
  TrayIcon(const TrayIcon&) = delete;
  TrayIcon& operator=(const TrayIcon&) = delete;
  TrayIcon(TrayIcon&&) = default;
  TrayIcon& operator=(TrayIcon&&) = default;

  bool Create(HWND sinkHwnd, UINT id, UINT callbackMessage, HICON icon, std::wstring tip,
              GUID guid = GUID{}, bool preferGuid = true);
  bool Destroy();
  bool Modify(HICON icon, std::wstring tip);
  bool Rebuild(UINT callbackMessage, HICON icon, std::wstring tip);
  bool Flash(bool on);
  bool GetScreenRect(RECT& rect) const;

  UINT Id() const { return id_; }
  bool Active() const { return active_; }
  bool UsesVersion4() const { return version4_; }
  bool UsesGuid() const { return mode_ == TrayIconMode::Guid; }

 private:
  bool AddInternal(HICON icon, std::wstring tip, bool useGuid);
  void FillNotifyIconData(void* nid, HICON icon, const std::wstring& tip, bool useGuid) const;

  HWND sinkHwnd_ = nullptr;
  UINT id_ = 0;
  GUID guid_{};
  bool preferGuid_ = true;
  TrayIconMode mode_ = TrayIconMode::HwndUid;
  UINT callbackMessage_ = 0;
  bool active_ = false;
  bool version4_ = false;
};

}  // namespace traynest::tray
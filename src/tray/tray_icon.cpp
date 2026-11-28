#include "tray/tray_icon.hpp"

#include "core/logger.hpp"
#include "core/tray_slot.hpp"

namespace traynest::tray {
namespace {

GUID MakeGuidFromId(UINT id) {
  GUID g{};
  g.Data1 = 0x8a4f2d10;
  g.Data2 = static_cast<WORD>(0x9000 + (id & 0x0FFF));
  g.Data3 = 0x4b23;
  g.Data4[0] = 0x8f;
  g.Data4[1] = 0x7a;
  g.Data4[2] = static_cast<BYTE>(id & 0xFF);
  g.Data4[3] = static_cast<BYTE>((id >> 8) & 0xFF);
  g.Data4[4] = 0x44;
  g.Data4[5] = 0x55;
  g.Data4[6] = 0x66;
  g.Data4[7] = 0x77;
  return g;
}

}  // namespace

bool TrayIcon::Create(HWND sinkHwnd, UINT id, UINT callbackMessage, HICON icon, std::wstring tip,
                      GUID guid, bool preferGuid) {
  sinkHwnd_ = sinkHwnd;
  id_ = id;
  callbackMessage_ = callbackMessage;
  preferGuid_ = preferGuid;
  guid_ = (guid.Data1 == 0) ? MakeGuidFromId(id) : guid;

  // 先把自己将占用的槽位(NIF_GUID 与 hwnd+uID 两种形态)从 Shell 里清掉:
  // 上一代实例被强杀 / 旧 TrayGuard 二进制留下的孤儿图标会永久霸占 GUID 槽,
  // 导致这里 NIM_ADD 失败回退出重复图标,或留下左右键无反应的僵尸图标。
  if (preferGuid_) {
    PurgeTrayNotifySlot(sinkHwnd_, id_, guid_);
  } else {
    ForceDeleteTrayNotifyIcon(sinkHwnd_, id_, nullptr);
  }

  if (preferGuid_ && AddInternal(icon, tip, true)) {
    mode_ = TrayIconMode::Guid;
    active_ = true;
    NOTIFYICONDATAW ver{};
    FillNotifyIconData(&ver, icon, tip, true);
    ver.uVersion = NOTIFYICON_VERSION_4;
    version4_ = Shell_NotifyIconW(NIM_SETVERSION, &ver) != FALSE;
    return true;
  }

  if (preferGuid_) {
    Logger::Instance().Warn("Tray icon NIF_GUID add failed; falling back to hwnd+uID.");
  }
  if (AddInternal(icon, tip, false)) {
    mode_ = TrayIconMode::HwndUid;
    active_ = true;
    NOTIFYICONDATAW ver{};
    FillNotifyIconData(&ver, icon, tip, false);
    ver.uVersion = NOTIFYICON_VERSION_4;
    version4_ = Shell_NotifyIconW(NIM_SETVERSION, &ver) != FALSE;
    return true;
  }
  return false;
}

void TrayIcon::FillNotifyIconData(void* out, HICON icon, const std::wstring& tip,
                                  bool useGuid) const {
  auto& nid = *static_cast<NOTIFYICONDATAW*>(out);
  nid = {};
  nid.cbSize = sizeof(nid);
  nid.hWnd = sinkHwnd_;
  nid.uID = id_;
  nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
  nid.uCallbackMessage = callbackMessage_;
  nid.hIcon = icon;
  wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
  if (useGuid) {
    nid.uFlags |= NIF_GUID;
    nid.guidItem = guid_;
  }
}

bool TrayIcon::AddInternal(HICON icon, std::wstring tip, bool useGuid) {
  NOTIFYICONDATAW nid{};
  FillNotifyIconData(&nid, icon, tip, useGuid);
  return Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
}

bool TrayIcon::Destroy() {
  if (!active_) {
    return true;
  }
  NOTIFYICONDATAW nid{};
  FillNotifyIconData(&nid, nullptr, L"", mode_ == TrayIconMode::Guid);
  bool ok = Shell_NotifyIconW(NIM_DELETE, &nid) != FALSE;
  if (!ok && mode_ == TrayIconMode::Guid) {
    NOTIFYICONDATAW nid2{};
    nid2.cbSize = sizeof(nid2);
    nid2.hWnd = sinkHwnd_;
    nid2.uID = id_;
    ok = Shell_NotifyIconW(NIM_DELETE, &nid2) != FALSE;
  }
  if (!ok && preferGuid_ && mode_ == TrayIconMode::HwndUid) {
    // 曾经以 GUID 添加过又回退的记录:再按 GUID 删一次,确保槽位不残留。
    ok = ForceDeleteTrayNotifyIcon(sinkHwnd_, id_, &guid_);
  }
  active_ = false;
  return ok;
}

bool TrayIcon::Modify(HICON icon, std::wstring tip) {
  if (!active_) {
    return false;
  }
  const bool useGuid = mode_ == TrayIconMode::Guid;
  NOTIFYICONDATAW nid{};
  FillNotifyIconData(&nid, icon, tip, useGuid);
  return Shell_NotifyIconW(NIM_MODIFY, &nid) != FALSE;
}

bool TrayIcon::Rebuild(UINT callbackMessage, HICON icon, std::wstring tip) {
  Destroy();
  return Create(sinkHwnd_, id_, callbackMessage, icon, tip, guid_, preferGuid_);
}

bool TrayIcon::GetScreenRect(RECT& rect) const {
  NOTIFYICONIDENTIFIER identifier{};
  identifier.cbSize = sizeof(identifier);
  identifier.hWnd = sinkHwnd_;
  identifier.uID = id_;
  if (UsesGuid()) {
    identifier.guidItem = guid_;
  }
  return active_ && SUCCEEDED(Shell_NotifyIconGetRect(&identifier, &rect));
}

bool TrayIcon::Flash(bool on) {
  if (!active_) {
    return false;
  }
  NOTIFYICONDATAW nid{};
  FillNotifyIconData(&nid, nullptr, L"", mode_ == TrayIconMode::Guid);
  nid.uFlags = NIF_INFO | (mode_ == TrayIconMode::Guid ? NIF_GUID : 0);
  nid.dwInfoFlags = on ? NIIF_INFO : NIIF_NONE;
  return Shell_NotifyIconW(NIM_MODIFY, &nid) != FALSE;
}

}  // namespace traynest::tray
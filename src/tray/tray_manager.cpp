#include "tray/tray_manager.hpp"

#include "ui/language.hpp"

#include "core/logger.hpp"
#include "core/strings.hpp"
#include "core/tray_slot.hpp"

#include <cstdio>
#include <filesystem>
#include <shellapi.h>
#include <unordered_set>
#include <vector>
#include <windowsx.h>

namespace traynest {
using ui::Tr;
namespace {

constexpr UINT kMasterTrayId = 1;

bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    char ca = a[i];
    char cb = b[i];
    if (ca >= 'A' && ca <= 'Z') {
      ca = static_cast<char>(ca - 'A' + 'a');
    }
    if (cb >= 'A' && cb <= 'Z') {
      cb = static_cast<char>(cb - 'A' + 'a');
    }
    if (ca != cb) {
      return false;
    }
  }
  return true;
}

}  // namespace

bool TrayManager::Initialize(HWND sinkHwnd, HICON masterIcon, int clickDebounceMs,
                             bool preferGuid) {
  sinkHwnd_ = sinkHwnd;
  preferGuid_ = preferGuid;
  debounceMs_ = std::max(350, clickDebounceMs);
  masterIconHandle_ = masterIcon;
  trayCallbackMessage_ = RegisterWindowMessageW(L"TrayNestShellNotify");
  if (trayCallbackMessage_ == 0) {
    trayCallbackMessage_ = WM_USER + 71;
  }

  menu_ = std::make_unique<traynest::tray::TrayMenu>([this](traynest::tray::TrayMenuCommand cmd) {
    HWND target = nullptr;
    if (!hidden_.empty()) {
      target = hidden_.begin()->first;
    }
    if (menuHandler_) {
      menuHandler_(cmd, target);
    }
  });

  if (!masterIcon_.Create(sinkHwnd_, kMasterTrayId, trayCallbackMessage_, masterIcon, L"TrayNest",
                          GUID{}, preferGuid_)) {
    Logger::Instance().Warn("master tray icon create failed");
  }
  masterVisible_ = masterIcon_.Active();
  SetTimer(sinkHwnd_, kFlashTimerId, 450, nullptr);
  return true;
}

void TrayManager::Shutdown() {
  if (sinkHwnd_ != nullptr) {
    KillTimer(sinkHwnd_, kFlashTimerId);
  }
  for (auto& [hwnd, entry] : hidden_) {
    entry.proxyIcon.Destroy();
  }
  hidden_.clear();
  proxyIdToHwnd_.clear();
  activityFlashByHwnd_.clear();
  masterIcon_.Destroy();
  if (blankIcon_ != nullptr) {
    DestroyIcon(blankIcon_);
    blankIcon_ = nullptr;
  }
}

void TrayManager::RefreshTooltips() {
  for (auto& [hwnd, entry] : hidden_) {
    entry.proxyIcon.Modify(entry.icon.get(), MakeProxyTip(entry));
  }
}

void TrayManager::RebuildAllIcons(HICON masterIcon) {
  masterIconHandle_ = masterIcon;
  masterIcon_.Destroy();
  masterVisible_ = false;
  SetMasterShownInternal(showMasterRequested_ || !hidden_.empty());
  std::vector<HWND> withoutProxy;
  for (auto& [hwnd, entry] : hidden_) {
    if (!entry.proxyIcon.Rebuild(trayCallbackMessage_, entry.icon.get(), MakeProxyTip(entry))) {
      withoutProxy.push_back(hwnd);
    }
  }
  if (!masterVisible_) {
    for (HWND hwnd : withoutProxy) {
      RestoreWindow(hwnd, false);
    }
  }
}

HICON TrayManager::EnsureBlankIcon() {
  if (blankIcon_ != nullptr) {
    return blankIcon_;
  }
  const int w = std::max(16, GetSystemMetrics(SM_CXSMICON));
  const int h = std::max(16, GetSystemMetrics(SM_CYSMICON));
  const DWORD andStride = ((static_cast<DWORD>(w) + 31) / 32) * 4;
  std::vector<BYTE> andMask(static_cast<std::size_t>(andStride) * static_cast<std::size_t>(h), 0xFF);
  std::vector<BYTE> xorBits(static_cast<std::size_t>(w) * 4 * static_cast<std::size_t>(h), 0);
  blankIcon_ = CreateIcon(GetModuleHandleW(nullptr), w, h, 1, 32, andMask.data(), xorBits.data());
  return blankIcon_;
}

std::wstring TrayManager::MakeProxyTip(const HiddenEntry& entry) const {
  std::wstring base = entry.title;
  if (base.empty() && !entry.exeName.empty()) {
    base = Utf8ToWide(entry.exeName);
  }
  if (base.empty()) {
    base = Tr(L"已收纳窗口", L"Window in tray");
  }
  return base + Tr(L" — 已隐藏在托盘(左键打开 / 右键菜单)", L" — In tray (left-click to restore)");
}

void TrayManager::SetMasterVisible(bool visible) {
  showMasterRequested_ = visible;
  SetMasterShownInternal(visible || !hidden_.empty());
}

void TrayManager::SetMasterShownInternal(bool visible) {
  if (visible == masterVisible_) {
    return;
  }
  if (visible) {
    if (masterIcon_.Create(sinkHwnd_, kMasterTrayId, trayCallbackMessage_, masterIconHandle_,
                           L"TrayNest", GUID{}, preferGuid_)) {
      masterVisible_ = true;
    }
  } else {
    masterIcon_.Destroy();
    masterVisible_ = false;
  }
}

std::size_t TrayManager::SyncExternalStates() {
  std::size_t changes = 0;
  for (auto it = hidden_.begin(); it != hidden_.end();) {
    const HWND hwnd = it->first;
    if (!IsWindow(hwnd)) {
      proxyIdToHwnd_.erase(it->second.proxyIcon.Id());
      activityFlashByHwnd_.erase(hwnd);
      it->second.proxyIcon.Destroy();
      it = hidden_.erase(it);
      ++changes;
      continue;
    }
    if (IsWindowVisible(hwnd)) {
      // 窗口被应用自身/其他途径恢复:必须撤掉代理图标,否则出现
      // 「窗口明明开着、托盘还挂着隐藏图标」的错乱显示,再点一下还会把
      // 用户刚打开的窗口重新吞进托盘。
      if (it->second.mutedByTray && unmuteHandler_) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != 0) {
          unmuteHandler_(pid);
        }
      }
      activityFlashByHwnd_.erase(hwnd);
      proxyIdToHwnd_.erase(it->second.proxyIcon.Id());
      it->second.proxyIcon.Destroy();
      it = hidden_.erase(it);
      ++changes;
      continue;
    }
    ++it;
  }
  return changes;
}

bool TrayManager::OnTrayTimer(WPARAM wParam) {
  if (wParam != kFlashTimerId) {
    return false;
  }
  if (!masterVisible_ && (showMasterRequested_ || !hidden_.empty())) {
    SetMasterShownInternal(true);
  }
  if (activityFlashByHwnd_.empty()) {
    return true;
  }
  flashPhase_ = !flashPhase_;
  HICON blank = flashPhase_ ? EnsureBlankIcon() : nullptr;
  for (const auto& [hwnd, exe] : activityFlashByHwnd_) {
    auto it = hidden_.find(hwnd);
    if (it == hidden_.end() || !IsWindow(hwnd)) {
      continue;
    }
    if (blank != nullptr) {
      it->second.proxyIcon.Modify(blank, MakeProxyTip(it->second));
    } else {
      it->second.proxyIcon.Modify(it->second.icon.get(), MakeProxyTip(it->second));
    }
  }
  return true;
}

bool TrayManager::OnTrayCallback(WPARAM wParam, LPARAM lParam, POINT* screenPtOut) {
  const UINT event = LOWORD(lParam);
  const bool version4 = HIWORD(lParam) != 0;
  const UINT id = version4 ? HIWORD(lParam) : static_cast<UINT>(wParam);
  const bool master = id == kMasterTrayId;
  HWND target = nullptr;
  const tray::TrayIcon* icon = &masterIcon_;
  if (!master) {
    const auto hit = proxyIdToHwnd_.find(id);
    if (hit == proxyIdToHwnd_.end()) {
      return false;
    }
    target = hit->second;
    if (!IsWindow(target)) {
      DiscardTracking(target);
      return true;
    }
    icon = &hidden_.at(target).proxyIcon;
  }
  if (!icon->Active() || version4 != icon->UsesVersion4()) {
    return false;
  }

  if ((version4 && event == WM_CONTEXTMENU) || (!version4 && event == WM_RBUTTONUP)) {
    POINT pt{};
    if (version4) {
      RECT rect{};
      if (icon->GetScreenRect(rect)) {
        pt = {rect.left + (rect.right - rect.left) / 2, rect.top};
      } else {
        GetCursorPos(&pt);
      }
    } else {
      GetCursorPos(&pt);
    }
    if (screenPtOut != nullptr) {
      *screenPtOut = pt;
    }
    if (master) {
      menu_->Show(sinkHwnd_, pt, hidden_.size());
    } else {
      ShowProxyContextMenu(target, pt);
    }
    return true;
  }

  if ((version4 && (event == NIN_SELECT || event == NIN_KEYSELECT ||
                    event == WM_LBUTTONUP)) ||
      (!version4 && event == WM_LBUTTONUP)) {
    if (!master) {
      if (!WithinDebounce(target)) {
        RestoreWindow(target, true);
      }
      return true;
    }
    const auto now = GetTickCount64();
    if (now - lastMasterLeftClickMs_ >= static_cast<std::uint64_t>(debounceMs_)) {
      lastMasterLeftClickMs_ = now;
      if (masterLeftClickHandler_) {
        masterLeftClickHandler_();
      } else if (!hidden_.empty()) {
        RestoreWindow(hidden_.begin()->first, true);
      }
    }
    return true;
  }
  return false;
}

void TrayManager::ShowProxyContextMenu(HWND target, const POINT& screenPt) {
  UniqueMenu menu(CreatePopupMenu());
  HMENU popup = menu.get();
  if (popup == nullptr) {
    return;
  }
  AppendMenuW(popup, MF_STRING | MF_DEFAULT, static_cast<UINT_PTR>(traynest::tray::TrayMenuCommand::Restore),
              Tr(L"打开窗口", L"Restore window"));
  AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(popup, MF_STRING, static_cast<UINT_PTR>(traynest::tray::TrayMenuCommand::OpenSettings),
              Tr(L"打开设置中心…", L"Open settings…"));
  AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(popup, MF_STRING, static_cast<UINT_PTR>(traynest::tray::TrayMenuCommand::ExitApp),
              Tr(L"真正退出", L"Quit app"));
  SetForegroundWindow(sinkHwnd_);
  const UINT cmd =
      TrackPopupMenu(popup, TPM_RIGHTBUTTON | TPM_RETURNCMD, screenPt.x, screenPt.y, 0, sinkHwnd_,
                     nullptr);
  PostMessageW(sinkHwnd_, WM_NULL, 0, 0);
  if (cmd != 0 && menuHandler_) {
    menuHandler_(static_cast<traynest::tray::TrayMenuCommand>(cmd), target);
  }
}

bool TrayManager::WithinDebounce(HWND hwnd) const {
  const auto it = recentRestores_.find(hwnd);
  return it != recentRestores_.end() &&
         GetTickCount64() - it->second < static_cast<std::uint64_t>(debounceMs_);
}

bool TrayManager::RetrackHiddenWindow(HiddenEntry entry) {
  if (!IsWindow(entry.hwnd) || hidden_.find(entry.hwnd) != hidden_.end()) {
    return false;
  }
  return TrackHiddenWindow(std::move(entry));
}

bool TrayManager::ForceExitTrackedWindow(HWND hwnd) {
  if (!IsWindow(hwnd)) {
    return false;
  }
  if (IsTracked(hwnd) && !RestoreWindow(hwnd, false)) {
    return false;
  }
  PostMessageW(hwnd, WM_CLOSE, 0, 0);
  return true;
}

UINT TrayManager::ProxyUidForRule(const std::string& ruleId, int slot) {
  if (ruleId.empty()) {
    return 50000u + static_cast<UINT>(slot);
  }
  return StableProxyUidFromRuleId(ruleId + "#" + std::to_string(slot));
}

GUID TrayManager::GuidForRule(const std::string& ruleId, int slot) {
  return ruleId.empty() ? GUID{} : GuidFromRuleId(ruleId + "#" + std::to_string(slot));
}

void TrayManager::PurgeStaleHiddenEntries() {
  for (auto it = hidden_.begin(); it != hidden_.end();) {
    if (!IsWindow(it->first)) {
      proxyIdToHwnd_.erase(it->second.proxyIcon.Id());
      activityFlashByHwnd_.erase(it->first);
      it->second.proxyIcon.Destroy();
      it = hidden_.erase(it);
    } else {
      ++it;
    }
  }
}

void TrayManager::PurgeShellSlotsForRules(const std::vector<std::string>& ruleIds) {
  if (sinkHwnd_ == nullptr || !preferGuid_) {
    return;
  }
  for (const auto& ruleId : ruleIds) {
    for (int slot = 0; slot < 8; ++slot) {
      const UINT uid = ProxyUidForRule(ruleId, slot);
      PurgeTrayNotifySlot(sinkHwnd_, uid, GuidForRule(ruleId, slot));
    }
  }
  // 主控槽位与旧 TrayGuard 二进制共用同一 GUID 派生算法,其残留由
  // TrayIcon::Create 内部的 PurgeTrayNotifySlot 在添加前统一清掉。
}

void TrayManager::DiscardTracking(HWND hwnd) {
  const auto it = hidden_.find(hwnd);
  if (it == hidden_.end()) {
    return;
  }
  proxyIdToHwnd_.erase(it->second.proxyIcon.Id());
  activityFlashByHwnd_.erase(hwnd);
  it->second.proxyIcon.Destroy();
  hidden_.erase(it);
  if (hidden_.empty() && !showMasterRequested_) {
    SetMasterShownInternal(false);
  }
}

bool TrayManager::TrackHiddenWindow(HiddenEntry entry) {
  if (entry.hwnd == nullptr || !IsWindow(entry.hwnd) || entry.ruleId.empty()) {
    return false;
  }
  PurgeStaleHiddenEntries();
  if (hidden_.contains(entry.hwnd)) {
    return false;
  }
  std::erase_if(recentRestores_, [this](const auto& item) {
    return !WithinDebounce(item.first);
  });
  int slot = 0;
  {
    std::unordered_set<int> usedSlots;
    for (const auto& [h, e] : hidden_) {
      if (e.ruleId == entry.ruleId) {
        usedSlots.insert(e.proxySlot);
      }
    }
    while (usedSlots.count(slot) != 0) {
      ++slot;
    }
  }
  entry.proxySlot = slot;
  UINT proxyId = ProxyUidForRule(entry.ruleId, slot);
  while (proxyIdToHwnd_.contains(proxyId)) {
    proxyId = proxyId == 29999 ? 100 : proxyId + 1;
  }
  const GUID guid = GuidForRule(entry.ruleId, slot);
  const std::wstring tip = MakeProxyTip(entry);
  if (!entry.proxyIcon.Create(sinkHwnd_, proxyId, trayCallbackMessage_, entry.icon.get(), tip,
                              guid, preferGuid_)) {
    Logger::Instance().Warn("proxy tray icon create failed");
    return false;
  }
  proxyIdToHwnd_[proxyId] = entry.hwnd;
  hidden_.emplace(entry.hwnd, std::move(entry));
  SetMasterShownInternal(true);
  return true;
}

bool TrayManager::RestoreWindow(HWND hwnd, bool userInitiated) {
  auto it = hidden_.find(hwnd);
  if (it == hidden_.end()) {
    Logger::Instance().Info(std::string("RestoreWindow: not tracked hwnd=") +
                            [&] { char b[32]; std::snprintf(b, sizeof(b), "0x%p", hwnd); return std::string(b); }());
    return false;
  }
  if (!WindowOps::RestoreWindow(hwnd, it->second.placement, userInitiated)) {
    Logger::Instance().Warn("Window restore failed; keeping its tray entry");
    return false;
  }
  if (it->second.mutedByTray && unmuteHandler_) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != 0) {
      unmuteHandler_(pid);
    }
  }
  if (userInitiated) {
    recentRestores_[hwnd] = GetTickCount64();
  }
  DiscardTracking(hwnd);
  return true;
}

bool TrayManager::ToggleByExeName(std::wstring_view exeBaseName) {
  const std::string want = WideToUtf8(exeBaseName);
  for (auto& [hwnd, entry] : hidden_) {
    if (EqualsIgnoreCaseAscii(entry.exeName, want)) {
      return RestoreWindow(hwnd, false);
    }
  }
  return false;
}

HWND TrayManager::FindVisibleWindowByExe(std::wstring_view exeBaseName) const {
  HWND found = nullptr;
  struct Ctx {
    std::wstring exe;
    HWND* out;
  } ctx{std::wstring(exeBaseName), &found};

  EnumWindows(
      [](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        if (!IsWindowVisible(hwnd)) {
          return TRUE;
        }
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == 0) {
          return TRUE;
        }
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!proc) {
          return TRUE;
        }
        wchar_t path[MAX_PATH]{};
        DWORD size = MAX_PATH;
        if (!QueryFullProcessImageNameW(proc, 0, path, &size)) {
          CloseHandle(proc);
          return TRUE;
        }
        CloseHandle(proc);
        const std::wstring base = std::filesystem::path(path).filename().wstring();
        if (_wcsicmp(base.c_str(), c->exe.c_str()) == 0) {
          *c->out = hwnd;
          return FALSE;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&ctx));
  return found;
}

void TrayManager::RestoreAll() {
  std::vector<HWND> keys;
  keys.reserve(hidden_.size());
  for (const auto& [hwnd, _] : hidden_) {
    keys.push_back(hwnd);
  }
  for (HWND hwnd : keys) {
    RestoreWindow(hwnd, false);
  }
}

std::vector<TrayManager::HiddenWindowInfo> TrayManager::SnapshotHidden() const {
  std::vector<HiddenWindowInfo> out;
  out.reserve(hidden_.size());
  for (const auto& [hwnd, entry] : hidden_) {
    HiddenWindowInfo snap;
    snap.hwnd = hwnd;
    snap.ruleId = entry.ruleId;
    snap.exeName = entry.exeName;
    snap.title = entry.title;
    snap.placement = entry.placement;
    snap.mutedByTray = entry.mutedByTray;
    out.push_back(std::move(snap));
  }
  return out;
}

void TrayManager::SetMenuHandler(std::function<void(traynest::tray::TrayMenuCommand, HWND)> handler) {
  menuHandler_ = std::move(handler);
}

void TrayManager::SetMasterLeftClickHandler(std::function<void()> handler) {
  masterLeftClickHandler_ = std::move(handler);
}

void TrayManager::SetUnmuteHandler(std::function<void(std::uint32_t pid)> handler) {
  unmuteHandler_ = std::move(handler);
}

void TrayManager::SetActivityFlash(HWND hwnd, bool flashing) {
  if (hwnd == nullptr) {
    return;
  }
  if (!flashing) {
    ClearActivityFlash(hwnd);
    return;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  std::string exe;
  if (pid != 0) {
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (proc) {
      wchar_t path[MAX_PATH]{};
      DWORD size = MAX_PATH;
      if (QueryFullProcessImageNameW(proc, 0, path, &size)) {
        exe = WideToUtf8(std::filesystem::path(path).filename().wstring());
      }
      CloseHandle(proc);
    }
  }
  if (!exe.empty()) {
    activityFlashByHwnd_[hwnd] = exe;
  }
}

void TrayManager::ClearActivityFlash(HWND hwnd) {
  const bool had = activityFlashByHwnd_.erase(hwnd) > 0;
  if (had) {
    // 停止闪烁时把图标恢复为真实帧,防止停在透明帧上看不见。
    auto it = hidden_.find(hwnd);
    if (it != hidden_.end() && IsWindow(hwnd)) {
      it->second.proxyIcon.Modify(it->second.icon.get(), MakeProxyTip(it->second));
    }
  }
}

std::vector<std::string> TrayManager::SnapshotActivityFlashExes() const {
  std::vector<std::string> out;
  out.reserve(activityFlashByHwnd_.size());
  for (const auto& [hwnd, exe] : activityFlashByHwnd_) {
    if (IsWindow(hwnd)) {
      out.push_back(exe);
    }
  }
  return out;
}

}  // namespace traynest

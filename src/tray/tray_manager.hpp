#pragma once

#include "core/raii.hpp"
#include "tray/tray_icon.hpp"
#include "tray/tray_menu.hpp"
#include "win32/window_ops.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace traynest {

struct HiddenEntry {
  HWND hwnd = nullptr;
  std::string ruleId;
  std::string exeName;
  std::wstring title;
  WindowPlacementSnapshot placement{};
  UniqueIcon icon;
  traynest::tray::TrayIcon proxyIcon;
  int proxySlot = -1;
  bool mutedByTray = false;

  HiddenEntry() = default;
  HiddenEntry(HiddenEntry&&) = default;
  HiddenEntry& operator=(HiddenEntry&&) = default;
  HiddenEntry(const HiddenEntry&) = delete;
  HiddenEntry& operator=(const HiddenEntry&) = delete;
};

class TrayManager {
 public:
  using ActionHandler = std::function<void(HWND, bool restore)>;

  bool Initialize(HWND sinkHwnd, HICON masterIcon, int clickDebounceMs,
                  bool preferGuid = true);
  void Shutdown();
  void RefreshTooltips();
  void RebuildAllIcons(HICON masterIcon);

  // 真正的显示/隐藏主控托盘图标(历史上只改 tooltip 是错误行为)。
  // 存在隐藏窗口时拒绝隐藏主控图标 —— 否则窗口无入口找回。
  void SetMasterVisible(bool visible);
  bool master_visible() const { return masterVisible_; }

  // 外部可见性同步:窗口被外部恢复/销毁时移除对应代理图标。返回变化数。
  std::size_t SyncExternalStates();
  // 闪烁帧定时器(由 daemon 的 WM_TIMER 转发)。
  bool OnTrayTimer(WPARAM wParam);

  bool OnTrayCallback(WPARAM wParam, LPARAM lParam, POINT* screenPtOut);

  bool TrackHiddenWindow(HiddenEntry entry);
  bool RestoreWindow(HWND hwnd, bool userInitiated);
  bool ToggleByExeName(std::wstring_view exeBaseName);
  HWND FindVisibleWindowByExe(std::wstring_view exeBaseName) const;
  void RestoreAll();
  bool RetrackHiddenWindow(HiddenEntry entry);
  bool ForceExitTrackedWindow(HWND hwnd);
  struct HiddenWindowInfo {
    HWND hwnd = nullptr;
    std::string ruleId;
    std::string exeName;
    std::wstring title;
    WindowPlacementSnapshot placement{};
    bool mutedByTray = false;
  };
  std::vector<HiddenWindowInfo> SnapshotHidden() const;

  void SetMenuHandler(std::function<void(traynest::tray::TrayMenuCommand, HWND)> handler);
  void SetMasterLeftClickHandler(std::function<void()> handler);
  void SetUnmuteHandler(std::function<void(std::uint32_t pid)> handler);

  void SetActivityFlash(HWND hwnd, bool flashing);
  void ClearActivityFlash(HWND hwnd);
  std::vector<std::string> SnapshotActivityFlashExes() const;

  void PurgeShellSlotsForRules(const std::vector<std::string>& ruleIds);
  bool IsTracked(HWND hwnd) const { return hidden_.contains(hwnd); }
  void DiscardTracking(HWND hwnd);

 private:
  HWND SinkHwnd() const { return sinkHwnd_; }
  void ShowProxyContextMenu(HWND target, const POINT& screenPt);
  bool WithinDebounce(HWND hwnd) const;
  std::wstring MakeProxyTip(const HiddenEntry& entry) const;
  void SetMasterShownInternal(bool visible);
  HICON EnsureBlankIcon();

  HWND sinkHwnd_ = nullptr;
  UINT trayCallbackMessage_ = 0;
  int debounceMs_ = 350;
  traynest::tray::TrayIcon masterIcon_;
  HICON masterIconHandle_ = nullptr;
  bool masterVisible_ = true;
  bool showMasterRequested_ = true;
  bool preferGuid_ = true;
  std::uint64_t lastMasterLeftClickMs_ = 0;
  std::map<HWND, HiddenEntry> hidden_;
  std::function<void(traynest::tray::TrayMenuCommand, HWND)> menuHandler_;
  std::function<void()> masterLeftClickHandler_;
  std::function<void(std::uint32_t pid)> unmuteHandler_;
  std::unique_ptr<traynest::tray::TrayMenu> menu_;
  std::map<HWND, std::string> activityFlashByHwnd_;
  std::map<UINT, HWND> proxyIdToHwnd_;
  std::map<HWND, std::uint64_t> recentRestores_;
  bool flashPhase_ = false;
  HICON blankIcon_ = nullptr;
  static constexpr UINT_PTR kFlashTimerId = 91;
  void PurgeStaleHiddenEntries();

  static UINT ProxyUidForRule(const std::string& ruleId, int slot = 0);
  static GUID GuidForRule(const std::string& ruleId, int slot = 0);
};

}  // namespace traynest

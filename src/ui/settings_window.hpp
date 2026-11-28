#pragma once

#include "ui/d2d_context.hpp"
#include "ui/hotkey_recorder.hpp"
#include "ui/window_spy.hpp"

#include <array>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <windows.h>

namespace traynest::ui {

enum class SettingsGlobalToggle {
  GlobalRightClickMin,
  RespectFullscreenDnd,
  EnableBossKey,
  BossKeyMute,
  LaunchAtStartup,
  RestoreAllOnExit,
  RunElevatedTask,
};

enum class OverviewCardKind { EnableNest, DisableNest };

struct OverviewAppCard {
  std::wstring title;
  std::wstring subtitle;
  OverviewCardKind kind = OverviewCardKind::EnableNest;
  int discoverableIndex = -1;
  int ruleIndex = -1;
};

struct RuleInspectorModel {
  std::wstring displayName;
  std::wstring exeName;
  std::wstring windowClass;
  std::wstring titlePattern = L"*";
  bool enabled = true;
  bool interceptMinimize = true;
  bool interceptClose = false;
  bool watchdogRelaunch = false;
  bool muteWhenInTray = false;
};

class SettingsWindow {
 public:
  bool Show(HWND owner);
  void Close();
  bool IsOpen() const { return hwnd_ != nullptr; }
  HWND Handle() const { return hwnd_; }
  void RaiseToForeground();
  void SyncLanguage(std::string choice);
  bool IsInTray() const { return inTray_; }
  bool WasMaximized() const { return trayPlacement_.showCmd == SW_SHOWMAXIMIZED; }
  void SetMinimizeHandler(std::function<bool()> handler) { minimizeHandler_ = std::move(handler); }
  void SetApplyHandler(std::function<void()> handler);
  void SetImportAhkHandler(std::function<void()> handler);
  void SetProtectSelectedAppHandler(std::function<void(int discoverableIndex)> handler);
  void SetDisableNestRuleHandler(std::function<void(int ruleIndex)> handler);
  void SetWindowPickedHandler(std::function<void(HWND)> handler);
  void SetActivePage(int page);
  void SetRefreshAppsHandler(std::function<void()> handler);
  void SetLanguageHandler(std::function<void(std::string)> handler);
  void SetBossKeyRecordedHandler(std::function<void(const RecordedHotkey&)> handler);
  void SetCloseHandler(std::function<void()> handler);
  void SetGlobalToggleHandler(
      std::function<void(SettingsGlobalToggle, bool enabled)> handler);
  void SetOverviewAppCards(std::vector<OverviewAppCard> cards);
  void SetOverviewFootnote(std::wstring runningLine, std::wstring hiddenLine);
  void SetStatus(std::wstring text);
  void SetRuleItems(std::vector<std::wstring> items);
  void SetHotkeyPanelItems(std::vector<std::wstring> items);
  void SetOptimizationPanelItems(std::vector<std::wstring> items);
  void SetSecurityPanelItems(std::vector<std::wstring> items);
  void SyncGlobalToggles(bool globalRightClickMin, bool fullscreenDnd, bool bossKey,
                         bool bossMute, bool launchAtStartup, bool restoreOnExit,
                         bool runElevated);
  void SetBossKeyDisplay(const std::wstring& text);
  void SetRuleSelectionHandler(std::function<void(int index)> handler);
  void SetSaveRuleHandler(std::function<void()> handler);
  void SetDeleteRuleHandler(std::function<void()> handler);
  void SetApplyNestPresetHandler(std::function<void()> handler);
  void LoadRuleInspector(const RuleInspectorModel& model);
  bool ReadRuleInspector(RuleInspectorModel& out) const;
  int GetSelectedRuleIndex() const { return selectedRuleIndex_; }
  void FocusRuleIndex(int index);
  bool IsDraftRule() const { return draftRule_; }

 private:
  static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
  void OnPaint();
  void BeginRuleDraft();
  void UpdateInspectorAvailability();
  void UpdateFont();
  RECT ClientLayoutRect() const;
  int Scale(int value) const;
  void UpdatePageLayout();
  void LayoutChrome();
  void RefreshDetailListForPage();
  void PumpPendingPaint();
  void ShowLanguageMenu();
  void LocalizeControls();
  void OverviewContentRect(RECT& out) const;
  int HitTestOverviewCard(int x, int y) const;
  void TriggerOverviewCard(int cardIndex);
  // ownerdraw 控件(现代扁平风,替换系统灰按钮/方框勾选):
  void OnDrawControl(void* drawItemStruct);
  void OnMeasureControl(void* measureItemStruct);
  void OnDrawListRow(void* drawItemStruct, HFONT font);
  bool IsToggleId(UINT id) const;
  bool ToggleValue(UINT id) const;
  void SetToggleValue(UINT id, bool on);
  bool IsPrimaryButtonId(UINT id) const;

  HWND hwnd_ = nullptr;
  HWND applyBtn_ = nullptr;
  HWND spyBtn_ = nullptr;
  HWND importBtn_ = nullptr;
  HWND addRuleBtn_ = nullptr;
  HWND languageBtn_ = nullptr;
  HWND hotkeyBtn_ = nullptr;
  HWND hotkeyLabel_ = nullptr;
  HWND ruleList_ = nullptr;
  HWND detailList_ = nullptr;
  HWND chkGlobalRc_ = nullptr;
  HWND chkFullscreenDnd_ = nullptr;
  HWND chkBoss_ = nullptr;
  HWND chkBossMute_ = nullptr;
  HWND chkStartup_ = nullptr;
  HWND chkRestoreExit_ = nullptr;
  HWND chkElevated_ = nullptr;
  HWND inspDisplayEdit_ = nullptr;
  HWND inspExeEdit_ = nullptr;
  HWND inspClassEdit_ = nullptr;
  HWND inspTitleEdit_ = nullptr;
  HWND inspChkEnabled_ = nullptr;
  HWND inspChkMin_ = nullptr;
  HWND inspChkClose_ = nullptr;
  HWND inspChkWatch_ = nullptr;
  HWND inspChkMute_ = nullptr;
  HWND saveRuleBtn_ = nullptr;
  HWND deleteRuleBtn_ = nullptr;
  HWND applyNestPresetBtn_ = nullptr;
  std::array<HWND, 5> navigation_{};
  HWND refreshAppsBtn_ = nullptr;
  std::function<void()> refreshAppsHandler_;
  bool draftRule_ = false;
  UINT dpi_ = 96;
  int selectedRuleIndex_ = -1;
  bool recordingHotkey_ = false;
  bool inTray_ = false;
  WINDOWPLACEMENT trayPlacement_{};
  std::string languageChoice_ = "auto";
  std::wstring bossKeyDisplay_ = L"Ctrl+Alt+Z";
  WindowSpy windowSpy_;
  int page_ = 0;
  D2dContext d2d_;
  HFONT uiFont_ = nullptr;
  std::map<UINT, bool> toggleState_;
  std::vector<std::wstring> hotkeyPanelItems_;
  std::vector<std::wstring> optimizationPanelItems_;
  std::vector<std::wstring> securityPanelItems_;
  std::function<void()> applyHandler_;
  std::function<void()> importAhkHandler_;
  std::function<void(int)> protectSelectedAppHandler_;
  std::function<void(int)> disableNestRuleHandler_;
  std::function<void(HWND)> windowPickedHandler_;
  std::vector<OverviewAppCard> overviewCards_;
  std::wstring overviewRunningLine_;
  std::wstring overviewHiddenLine_;
  std::array<std::wstring, 5> status_;
  int overviewScrollPx_ = 0;
  int overviewHoverCard_ = -1;
  std::function<void(std::string)> languageHandler_;
  std::function<bool()> minimizeHandler_;
  std::function<void(const RecordedHotkey&)> bossKeyRecordedHandler_;
  std::function<void()> closeHandler_;
  std::function<void(SettingsGlobalToggle, bool)> globalToggleHandler_;
  std::function<void(int)> ruleSelectionHandler_;
  std::function<void()> saveRuleHandler_;
  std::function<void()> deleteRuleHandler_;
  std::function<void()> applyNestPresetHandler_;
};

}  // namespace traynest::ui
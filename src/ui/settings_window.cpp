#include "ui/settings_window.hpp"

#include "core/raii.hpp"
#include "ui/language.hpp"
#include "ui/widgets.hpp"

#include <algorithm>
#include <dwmapi.h>
#include <filesystem>
#include <windowsx.h>

namespace traynest::ui {
namespace {

constexpr int kSidebarWidth = 218;
constexpr int kContentLeft = kSidebarWidth + 28;
constexpr int kContentPadding = 28;
constexpr int kActionTop = 116;
constexpr int kFooterHeight = 58;
constexpr int kRulesTop = 176;
constexpr wchar_t kClass[] = L"TrayNestSettingsWindow";

const std::array<const wchar_t*, 5> PageTitles() { return {Tr(L"一键收纳", L"Quick setup"), Tr(L"应用规则", L"App rules"), Tr(L"触发与热键", L"Triggers and shortcuts"), Tr(L"优化开关", L"Behavior"),
                                           Tr(L"启动与恢复", L"Startup and recovery")}; }

const std::array<const wchar_t*, 5> PageHints() { return {
    Tr(L"为正在运行的应用开启收纳。以后点应用的最小化或关闭按钮即可收纳，点应用的托盘图标恢复。", L"Enable tray behavior for a running app. Minimize or close its window to send it to the tray. Click its tray icon to restore it."),
    Tr(L"手动填写、从窗口识别或导入规则。选择左侧规则后，可在右侧调整匹配条件和收纳行为。", L"Add rules manually, from a window, or from a file. Select a rule to edit its matching and behavior."),
    Tr(L"设置快捷键和触发方式。启用老板键后，按录制的组合键可批量隐藏或恢复窗口。", L"Set shortcuts and triggers. Enable the hide shortcut to send managed windows to the tray or restore them together."),
    Tr(L"控制全屏时是否暂停收纳拦截，并查看当前的托盘和虚拟桌面设置。", L"Pause interception when an app is full screen and review tray and virtual desktop settings."),
    Tr(L"管理 Windows 登录时的后台启动，并设置退出 TrayNest 时怎样恢复已收纳窗口。", L"Manage startup at Windows sign-in and choose how windows are restored when TrayNest exits."),
}; }

// ---- GDI 配色(与 D2D 令牌一致) ----
struct Palette {
  COLORREF canvas, card, cardSoft, accent, accentSoft, text1, text2, border, hover;
};
Palette GetPalette() {
  return Palette{RGB(244, 246, 250), RGB(255, 255, 255), RGB(234, 239, 247), RGB(37, 99, 235),
                 RGB(219, 234, 254), RGB(17, 24, 39), RGB(107, 114, 128), RGB(220, 227, 238),
                 RGB(240, 244, 251)};
}


enum : UINT {
  IDC_APPLY_BTN = 3002,
  IDC_SPY_BTN = 3003,
  IDC_IMPORT_AHK_BTN = 3004,
  IDC_ADD_RULE_BTN = 3005,
  IDC_LANGUAGE_BTN = 3006,
  IDC_HOTKEY_BTN = 3007,
  IDC_HOTKEY_LABEL = 3008,
  IDC_RULE_LIST = 3010,
  IDC_DETAIL_LIST = 3011,
  IDC_CHK_GLOBAL_RC = 3020,
  IDC_CHK_FULLSCREEN = 3021,
  IDC_CHK_BOSS = 3022,
  IDC_CHK_BOSS_MUTE = 3023,
  IDC_CHK_STARTUP = 3024,
  IDC_CHK_RESTORE_EXIT = 3025,
  IDC_CHK_ELEVATED = 3026,
  IDC_INSP_DISPLAY = 3030,
  IDC_INSP_EXE = 3031,
  IDC_INSP_CLASS = 3032,
  IDC_INSP_TITLE = 3033,
  IDC_INSP_CHK_ENABLED = 3034,
  IDC_INSP_CHK_MIN = 3035,
  IDC_INSP_CHK_CLOSE = 3036,
  IDC_INSP_CHK_WATCH = 3037,
  IDC_INSP_CHK_MUTE = 3038,
  IDC_SAVE_RULE_BTN = 3039,
  IDC_DELETE_RULE_BTN = 3040,
  IDC_APPLY_NEST_PRESET_BTN = 3043,
  IDC_REFRESH_APPS_BTN = 3044,
  IDC_NAV_FIRST = 3100,
};

constexpr int kInspectorWidth = 356;
constexpr int kOverviewCardH = 56;
constexpr int kOverviewCardGap = 8;

// ownerdraw 扁平按钮:WM_DRAWITEM 统一绘制(主按钮 accent 填充,次按钮描边)。
HWND CreateThemedButton(HWND parent, HFONT font, const wchar_t* text, UINT id, int x, int y, int w,
                        int h) {
  HWND btn = CreateWindowExW(0, L"BUTTON", text,
                             WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, x, y, w, h, parent,
                             reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
  if (btn != nullptr && font != nullptr) {
    SendMessageW(btn, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  }
  return btn;
}

// ownerdraw 勾选行:状态由 SettingsWindow::toggleState_ 管理。
HWND CreateThemedCheck(HWND parent, HFONT font, const wchar_t* text, UINT id, int x, int y, int w,
                       int h) {
  HWND chk = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                             x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                             GetModuleHandleW(nullptr), nullptr);
  if (chk != nullptr && font != nullptr) {
    SendMessageW(chk, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  }
  return chk;
}

HWND CreateThemedEdit(HWND parent, HFONT font, UINT id, const wchar_t* cue) {
  HWND edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 100,
                              26, parent, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), GetModuleHandleW(nullptr),
                              nullptr);
  if (edit != nullptr) {
    if (font != nullptr) {
      SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(7, 7));
    if (cue != nullptr) {
      SendMessageW(edit, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(cue));
    }
  }
  return edit;
}

void FillList(HWND list, const std::vector<std::wstring>& lines) {
  if (list == nullptr) {
    return;
  }
  SendMessageW(list, LB_RESETCONTENT, 0, 0);
  for (const auto& line : lines) {
    SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
  }
}

void RaiseWindowToForeground(HWND hwnd) {
  if (hwnd == nullptr) {
    return;
  }
  AllowSetForegroundWindow(ASFW_ANY);
  HWND fg = GetForegroundWindow();
  DWORD fgThread = fg != nullptr ? GetWindowThreadProcessId(fg, nullptr) : 0;
  const DWORD curThread = GetCurrentThreadId();
  const BOOL attached =
      fgThread != 0 && fgThread != curThread ? AttachThreadInput(curThread, fgThread, TRUE) : FALSE;
  ShowWindow(hwnd, SW_RESTORE);
  SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  SetForegroundWindow(hwnd);
  BringWindowToTop(hwnd);
  SetFocus(hwnd);
  FlashWindow(hwnd, TRUE);
  if (attached) {
    AttachThreadInput(curThread, fgThread, FALSE);
  }
}

}  // namespace

void SettingsWindow::SetApplyHandler(std::function<void()> handler) {
  applyHandler_ = std::move(handler);
}

void SettingsWindow::SetImportAhkHandler(std::function<void()> handler) {
  importAhkHandler_ = std::move(handler);
}

void SettingsWindow::SetProtectSelectedAppHandler(std::function<void(int)> handler) {
  protectSelectedAppHandler_ = std::move(handler);
}

void SettingsWindow::SetDisableNestRuleHandler(std::function<void(int)> handler) {
  disableNestRuleHandler_ = std::move(handler);
}

void SettingsWindow::SetStatus(std::wstring text) {
  status_[page_] = std::move(text);
  if (hwnd_ != nullptr) {
    InvalidateRect(hwnd_, nullptr, FALSE);
  }
}

void SettingsWindow::SetRefreshAppsHandler(std::function<void()> handler) {
  refreshAppsHandler_ = std::move(handler);
}

void SettingsWindow::SetWindowPickedHandler(std::function<void(HWND)> handler) {
  windowPickedHandler_ = std::move(handler);
}

void SettingsWindow::SetActivePage(int page) {
  if (page < 0 || page > 4) {
    return;
  }
  page_ = page;
  if (hwnd_ != nullptr) {
    UpdatePageLayout();
    InvalidateRect(hwnd_, nullptr, TRUE);
  }
}

void SettingsWindow::SetLanguageHandler(std::function<void(std::string)> handler) {
  languageHandler_ = std::move(handler);
}

void SettingsWindow::ShowLanguageMenu() {
  UniqueMenu menu(CreatePopupMenu());
  if (!menu) {
    return;
  }
  for (UINT i = 0; i < kLanguages.size(); ++i) {
    const auto& language = kLanguages[i];
    AppendMenuW(menu.get(), MF_STRING | (languageChoice_ == language.code ? MF_CHECKED : 0),
                i + 1, i == 0 ? Tr(L"跟随系统", L"Follow Windows") : language.label);
  }
  RECT anchor{};
  GetWindowRect(languageBtn_, &anchor);
  SetForegroundWindow(hwnd_);
  const UINT choice = TrackPopupMenu(menu.get(), TPM_RETURNCMD | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON,
                                    anchor.left, anchor.top, 0, hwnd_, nullptr);
  PostMessageW(hwnd_, WM_NULL, 0, 0);
  if (choice > 0 && choice <= kLanguages.size() && languageHandler_) {
    languageHandler_(kLanguages[choice - 1].code);
  }
}

void SettingsWindow::SetBossKeyRecordedHandler(std::function<void(const RecordedHotkey&)> handler) {
  bossKeyRecordedHandler_ = std::move(handler);
}

void SettingsWindow::SetCloseHandler(std::function<void()> handler) {
  closeHandler_ = std::move(handler);
}

void SettingsWindow::SetGlobalToggleHandler(
    std::function<void(SettingsGlobalToggle, bool enabled)> handler) {
  globalToggleHandler_ = std::move(handler);
}

void SettingsWindow::SetRuleSelectionHandler(std::function<void(int index)> handler) {
  ruleSelectionHandler_ = std::move(handler);
}

void SettingsWindow::SetSaveRuleHandler(std::function<void()> handler) {
  saveRuleHandler_ = std::move(handler);
}

void SettingsWindow::SetDeleteRuleHandler(std::function<void()> handler) {
  deleteRuleHandler_ = std::move(handler);
}

void SettingsWindow::SetApplyNestPresetHandler(std::function<void()> handler) {
  applyNestPresetHandler_ = std::move(handler);
}

void SettingsWindow::LoadRuleInspector(const RuleInspectorModel& model) {
  auto setText = [this](UINT id, const std::wstring& text) {
    if (hwnd_ == nullptr) {
      return;
    }
    HWND edit = GetDlgItem(hwnd_, id);
    if (edit != nullptr) {
      SetWindowTextW(edit, text.c_str());
    }
  };
  setText(IDC_INSP_DISPLAY, model.displayName);
  setText(IDC_INSP_EXE, model.exeName);
  setText(IDC_INSP_CLASS, model.windowClass);
  setText(IDC_INSP_TITLE, model.titlePattern);
  SetToggleValue(IDC_INSP_CHK_ENABLED, model.enabled);
  SetToggleValue(IDC_INSP_CHK_MIN, model.interceptMinimize);
  SetToggleValue(IDC_INSP_CHK_CLOSE, model.interceptClose);
  SetToggleValue(IDC_INSP_CHK_WATCH, model.watchdogRelaunch);
  SetToggleValue(IDC_INSP_CHK_MUTE, model.muteWhenInTray);
}

void SettingsWindow::FocusRuleIndex(int index) {
  if (ruleList_ == nullptr || index < 0) {
    return;
  }
  if (SendMessageW(ruleList_, LB_SETCURSEL, static_cast<WPARAM>(index), 0) == LB_ERR) {
    return;
  }
  selectedRuleIndex_ = index;
  draftRule_ = false;
  UpdateInspectorAvailability();
  if (ruleSelectionHandler_) {
    ruleSelectionHandler_(index);
  }
}

bool SettingsWindow::ReadRuleInspector(RuleInspectorModel& out) const {
  auto readEdit = [](HWND hwnd) -> std::wstring {
    if (hwnd == nullptr) {
      return {};
    }
    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) {
      return {};
    }
    std::wstring text(static_cast<std::size_t>(len + 1), L'\0');
    GetWindowTextW(hwnd, text.data(), len + 1);
    text.resize(static_cast<std::size_t>(len));
    return text;
  };
  out.displayName = readEdit(hwnd_ != nullptr ? GetDlgItem(hwnd_, IDC_INSP_DISPLAY) : nullptr);
  out.exeName = readEdit(hwnd_ != nullptr ? GetDlgItem(hwnd_, IDC_INSP_EXE) : nullptr);
  out.windowClass = readEdit(hwnd_ != nullptr ? GetDlgItem(hwnd_, IDC_INSP_CLASS) : nullptr);
  out.titlePattern = readEdit(hwnd_ != nullptr ? GetDlgItem(hwnd_, IDC_INSP_TITLE) : nullptr);
  if (out.titlePattern.empty()) {
    out.titlePattern = L"*";
  }
  out.enabled = ToggleValue(IDC_INSP_CHK_ENABLED);
  out.interceptMinimize = ToggleValue(IDC_INSP_CHK_MIN);
  out.interceptClose = ToggleValue(IDC_INSP_CHK_CLOSE);
  out.watchdogRelaunch = ToggleValue(IDC_INSP_CHK_WATCH);
  out.muteWhenInTray = ToggleValue(IDC_INSP_CHK_MUTE);
  return true;
}

bool SettingsWindow::IsToggleId(UINT id) const {
  switch (id) {
    case IDC_CHK_GLOBAL_RC:
    case IDC_CHK_FULLSCREEN:
    case IDC_CHK_BOSS:
    case IDC_CHK_BOSS_MUTE:
    case IDC_CHK_STARTUP:
    case IDC_CHK_RESTORE_EXIT:
    case IDC_CHK_ELEVATED:
    case IDC_INSP_CHK_ENABLED:
    case IDC_INSP_CHK_MIN:
    case IDC_INSP_CHK_CLOSE:
    case IDC_INSP_CHK_WATCH:
    case IDC_INSP_CHK_MUTE:
      return true;
    default:
      return false;
  }
}

bool SettingsWindow::ToggleValue(UINT id) const {
  const auto it = toggleState_.find(id);
  return it != toggleState_.end() && it->second;
}

void SettingsWindow::SetToggleValue(UINT id, bool on) {
  toggleState_[id] = on;
  if (hwnd_ != nullptr) {
    InvalidateRect(GetDlgItem(hwnd_, id), nullptr, TRUE);
  }
}

bool SettingsWindow::IsPrimaryButtonId(UINT id) const {
  return id == IDC_ADD_RULE_BTN || id == IDC_SAVE_RULE_BTN;
}

void SettingsWindow::SyncLanguage(std::string choice) {
  languageChoice_ = std::move(choice);
  if (hwnd_ != nullptr) {
    LocalizeControls();
    status_ = {};
    RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
  }
}

void SettingsWindow::SetOverviewAppCards(std::vector<OverviewAppCard> cards) {
  overviewCards_ = std::move(cards);
  overviewScrollPx_ = 0;
  overviewHoverCard_ = -1;
  if (hwnd_ != nullptr && page_ == 0) {
    InvalidateRect(hwnd_, nullptr, FALSE);
  }
}

void SettingsWindow::SetOverviewFootnote(std::wstring runningLine, std::wstring hiddenLine) {
  overviewRunningLine_ = std::move(runningLine);
  overviewHiddenLine_ = std::move(hiddenLine);
  if (hwnd_ != nullptr && page_ == 0) {
    InvalidateRect(hwnd_, nullptr, FALSE);
  }
}

void SettingsWindow::OverviewContentRect(RECT& out) const {
  out = {0, 0, 0, 0};
  if (hwnd_ == nullptr) {
    return;
  }
  const RECT client = ClientLayoutRect();
  out = {kContentLeft, kRulesTop, client.right - kContentPadding,
         client.bottom - kFooterHeight - 46};
}

int SettingsWindow::HitTestOverviewCard(int x, int y) const {
  if (page_ != 0 || overviewCards_.empty()) {
    return -1;
  }
  RECT area{};
  OverviewContentRect(area);
  if (x < area.left || x >= area.right || y < area.top || y >= area.bottom) {
    return -1;
  }
  const int relY = y - area.top + overviewScrollPx_;
  const int stride = kOverviewCardH + kOverviewCardGap;
  const int idx = relY / stride;
  if (idx < 0 || idx >= static_cast<int>(overviewCards_.size())) {
    return -1;
  }
  const int cardTop = idx * stride;
  if (relY < cardTop || relY >= cardTop + kOverviewCardH) {
    return -1;
  }
  return idx;
}

void SettingsWindow::TriggerOverviewCard(int cardIndex) {
  if (cardIndex < 0 || cardIndex >= static_cast<int>(overviewCards_.size())) {
    return;
  }
  const auto& card = overviewCards_[static_cast<std::size_t>(cardIndex)];
  if (card.kind == OverviewCardKind::DisableNest) {
    if (card.ruleIndex >= 0 && disableNestRuleHandler_) {
      disableNestRuleHandler_(card.ruleIndex);
    }
    return;
  }
  const int idx = card.discoverableIndex;
  if (idx >= 0 && protectSelectedAppHandler_) {
    protectSelectedAppHandler_(idx);
  }
}

void SettingsWindow::SetRuleItems(std::vector<std::wstring> items) {
  FillList(ruleList_, items);
  if (items.empty() && !draftRule_) {
    selectedRuleIndex_ = -1;
    LoadRuleInspector({});
    UpdateInspectorAvailability();
  }
}

void SettingsWindow::SetHotkeyPanelItems(std::vector<std::wstring> items) {
  hotkeyPanelItems_ = std::move(items);
  if (page_ == 2) {
    RefreshDetailListForPage();
  }
}

void SettingsWindow::SetOptimizationPanelItems(std::vector<std::wstring> items) {
  optimizationPanelItems_ = std::move(items);
  if (page_ == 3) {
    RefreshDetailListForPage();
  }
}

void SettingsWindow::SetSecurityPanelItems(std::vector<std::wstring> items) {
  securityPanelItems_ = std::move(items);
  if (page_ == 4) {
    RefreshDetailListForPage();
  }
}

void SettingsWindow::SetBossKeyDisplay(const std::wstring& text) {
  bossKeyDisplay_ = text;
  if (hotkeyLabel_ != nullptr) {
    SetWindowTextW(hotkeyLabel_, text.c_str());
  }
}

void SettingsWindow::SyncGlobalToggles(bool globalRightClickMin, bool fullscreenDnd, bool bossKey,
                                       bool bossMute, bool launchAtStartup, bool restoreOnExit,
                                       bool runElevated) {
  SetToggleValue(IDC_CHK_GLOBAL_RC, globalRightClickMin);
  SetToggleValue(IDC_CHK_FULLSCREEN, fullscreenDnd);
  SetToggleValue(IDC_CHK_BOSS, bossKey);
  SetToggleValue(IDC_CHK_BOSS_MUTE, bossMute);
  SetToggleValue(IDC_CHK_STARTUP, launchAtStartup);
  SetToggleValue(IDC_CHK_RESTORE_EXIT, restoreOnExit);
  SetToggleValue(IDC_CHK_ELEVATED, runElevated);
}

void SettingsWindow::RefreshDetailListForPage() {
  if (detailList_ == nullptr) {
    return;
  }
  if (page_ == 2) {
    FillList(detailList_, hotkeyPanelItems_);
  } else if (page_ == 3) {
    FillList(detailList_, optimizationPanelItems_);
  } else if (page_ == 4) {
    FillList(detailList_, securityPanelItems_);
  } else {
    FillList(detailList_, {});
  }
}

int SettingsWindow::Scale(int value) const {
  return MulDiv(value, static_cast<int>(dpi_), 96);
}

RECT SettingsWindow::ClientLayoutRect() const {
  RECT rc{};
  GetClientRect(hwnd_, &rc);
  rc.right = MulDiv(rc.right, 96, static_cast<int>(dpi_));
  rc.bottom = MulDiv(rc.bottom, 96, static_cast<int>(dpi_));
  return rc;
}

void SettingsWindow::BeginRuleDraft() {
  selectedRuleIndex_ = -1;
  draftRule_ = true;
  SendMessageW(ruleList_, LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
  RuleInspectorModel model;
  model.interceptClose = true;
  LoadRuleInspector(model);
  UpdateInspectorAvailability();
  SetStatus(Tr(L"填写进程名，例如 notepad.exe，然后点击「创建规则」。", L"Enter a process name such as notepad.exe, then select Create rule."));
  SetFocus(inspExeEdit_);
}

void SettingsWindow::UpdateInspectorAvailability() {
  const bool editing = draftRule_ || selectedRuleIndex_ >= 0;
  for (HWND control : {inspDisplayEdit_, inspExeEdit_, inspClassEdit_, inspTitleEdit_,
                       inspChkEnabled_, inspChkMin_, inspChkClose_, inspChkWatch_, inspChkMute_,
                       saveRuleBtn_}) {
    EnableWindow(control, editing);
    ShowWindow(control, page_ == 1 && editing ? SW_SHOW : SW_HIDE);
  }
  ShowWindow(deleteRuleBtn_, page_ == 1 && selectedRuleIndex_ >= 0 ? SW_SHOW : SW_HIDE);
  ShowWindow(applyNestPresetBtn_, page_ == 1 && selectedRuleIndex_ >= 0 ? SW_SHOW : SW_HIDE);
  SetWindowTextW(saveRuleBtn_, draftRule_ ? Tr(L"创建规则", L"Create rule") : Tr(L"保存规则", L"Save rule"));
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::UpdatePageLayout() {
  const auto show = [](HWND hwnd, bool visible) {
    if (hwnd != nullptr) {
      ShowWindow(hwnd, visible ? SW_SHOW : SW_HIDE);
    }
  };
  for (HWND control : {ruleList_, spyBtn_, importBtn_, addRuleBtn_, inspDisplayEdit_, inspExeEdit_,
                       inspClassEdit_, inspTitleEdit_, inspChkEnabled_, inspChkMin_, inspChkClose_,
                       inspChkWatch_, inspChkMute_, applyNestPresetBtn_, saveRuleBtn_, deleteRuleBtn_}) {
    show(control, page_ == 1);
  }
  for (HWND control : {hotkeyBtn_, hotkeyLabel_, chkGlobalRc_, chkBoss_, chkBossMute_}) {
    show(control, page_ == 2);
  }
  for (HWND control : {chkStartup_, chkRestoreExit_, chkElevated_}) {
    show(control, page_ == 4);
  }
  show(refreshAppsBtn_, page_ == 0);
  show(chkFullscreenDnd_, page_ == 3);
  show(detailList_, page_ >= 2);
  UpdateInspectorAvailability();
  RefreshDetailListForPage();
  LayoutChrome();
  for (HWND button : navigation_) {
    InvalidateRect(button, nullptr, FALSE);
  }
}

void SettingsWindow::LayoutChrome() {
  if (hwnd_ == nullptr) {
    return;
  }
  const RECT rc = ClientLayoutRect();
  const int contentW = static_cast<int>(rc.right) - kContentLeft - kContentPadding;
  const int footer = rc.bottom - kFooterHeight;
  const auto place = [this](HWND control, int x, int y, int width, int height) {
    if (control != nullptr) {
      SetWindowPos(control, nullptr, Scale(x), Scale(y), Scale(std::max(1, width)),
                   Scale(std::max(1, height)), SWP_NOZORDER | SWP_NOACTIVATE);
    }
  };
  for (int i = 0; i < static_cast<int>(navigation_.size()); ++i) {
    place(navigation_[i], 14, 76 + i * 46, kSidebarWidth - 28, 38);
  }
  place(languageBtn_, 14, footer + 12, kSidebarWidth - 28, 34);
  place(applyBtn_, rc.right - kContentPadding - 120, footer + 12, 120, 34);
  place(refreshAppsBtn_, rc.right - kContentPadding - 126, kActionTop, 126, 32);

  if (page_ == 1) {
    place(addRuleBtn_, kContentLeft, kActionTop, 132, 34);
    place(spyBtn_, kContentLeft + 142, kActionTop, 120, 34);
    place(importBtn_, kContentLeft + 272, kActionTop, 116, 34);
    const int inspX = rc.right - kContentPadding - kInspectorWidth;
    place(ruleList_, kContentLeft, kRulesTop + 26, inspX - kContentLeft - 18,
          footer - kRulesTop - 44);
    int y = kRulesTop + 26;
    constexpr int kLabelWidth = 104;
    for (HWND field : {inspExeEdit_, inspDisplayEdit_, inspClassEdit_, inspTitleEdit_}) {
      place(field, inspX + kLabelWidth, y, kInspectorWidth - kLabelWidth, 28);
      y += 34;
    }
    y += 4;
    for (HWND check : {inspChkEnabled_, inspChkMin_, inspChkClose_, inspChkWatch_, inspChkMute_}) {
      place(check, inspX, y, kInspectorWidth, 28);
      y += 29;
    }
    y += 6;
    place(saveRuleBtn_, inspX, y, 100, 34);
    place(applyNestPresetBtn_, inspX + 108, y, 136, 34);
    place(deleteRuleBtn_, inspX + 252, y, 104, 34);
  } else if (page_ >= 2) {
    int y = kActionTop;
    if (page_ == 2) {
      place(hotkeyBtn_, kContentLeft, y, 124, 34);
      place(hotkeyLabel_, kContentLeft + 136, y + 6, 172, 24);
      y += 48;
      for (HWND check : {chkGlobalRc_, chkBoss_, chkBossMute_}) {
        place(check, kContentLeft, y, contentW, 32);
        y += 36;
      }
    } else if (page_ == 3) {
      place(chkFullscreenDnd_, kContentLeft, y, contentW, 32);
      y += 36;
    } else {
      for (HWND check : {chkStartup_, chkElevated_, chkRestoreExit_}) {
        place(check, kContentLeft, y, contentW, 32);
        y += 36;
      }
    }
    place(detailList_, kContentLeft, y + 22, contentW, footer - y - 42);
  }
}

void SettingsWindow::PumpPendingPaint() {
  if (hwnd_ == nullptr) {
    return;
  }
  MSG msg{};
  for (int i = 0; i < 8; ++i) {
    while (PeekMessageW(&msg, hwnd_, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (!IsWindowVisible(hwnd_)) {
      break;
    }
    break;
  }
}

void SettingsWindow::RaiseToForeground() {
  if (hwnd_ != nullptr) {
    if (!IsWindowVisible(hwnd_) && trayPlacement_.length != 0) {
      const bool maximized = WasMaximized();
      SetWindowPlacement(hwnd_, &trayPlacement_);
      ShowWindow(hwnd_, maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
      if (IsWindowVisible(hwnd_)) {
        trayPlacement_ = {};
        inTray_ = false;
        SetForegroundWindow(hwnd_);
      }
      return;
    }
    RaiseWindowToForeground(hwnd_);
  }
}

bool SettingsWindow::Show(HWND owner) {
  if (hwnd_ != nullptr) {
    RaiseToForeground();
    return IsWindowVisible(hwnd_) != FALSE;
  }
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(101));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    registered = true;
  }
  POINT cursor{};
  GetCursorPos(&cursor);
  MONITORINFO monitor{sizeof(monitor)};
  GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &monitor);
  hwnd_ = CreateWindowExW(0, kClass, L"TrayNest", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                          monitor.rcWork.left, monitor.rcWork.top, 1000, 690, owner, nullptr,
                          GetModuleHandleW(nullptr), this);
  if (!hwnd_) {
    return false;
  }
  dpi_ = GetDpiForWindow(hwnd_);
  BOOL dark = FALSE;
  DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));
  if (!d2d_.Initialize(hwnd_)) {
    Close();
    return false;
  }

  const RECT work = monitor.rcWork;
  const int w = std::min(Scale(1000), static_cast<int>(work.right - work.left));
  const int h = std::min(Scale(690), static_cast<int>(work.bottom - work.top));
  SetWindowPos(hwnd_, nullptr, work.left + (work.right - work.left - w) / 2,
               work.top + (work.bottom - work.top - h) / 2, w, h,
               SWP_NOZORDER | SWP_NOACTIVATE);

  const auto button = [this](const wchar_t* label, UINT id) {
    return CreateThemedButton(hwnd_, nullptr, label, id, 0, 0, 0, 0);
  };
  const auto check = [this](const wchar_t* label, UINT id) {
    return CreateThemedCheck(hwnd_, nullptr, label, id, 0, 0, 0, 0);
  };
  applyBtn_ = button(L"", IDC_APPLY_BTN);
  languageBtn_ = button(L"", IDC_LANGUAGE_BTN);
  spyBtn_ = button(L"", IDC_SPY_BTN);
  importBtn_ = button(L"", IDC_IMPORT_AHK_BTN);
  addRuleBtn_ = button(L"", IDC_ADD_RULE_BTN);
  refreshAppsBtn_ = button(L"", IDC_REFRESH_APPS_BTN);
  hotkeyBtn_ = button(L"", IDC_HOTKEY_BTN);
  for (UINT i = 0; i < navigation_.size(); ++i) {
    navigation_[i] = button(PageTitles()[i], IDC_NAV_FIRST + i);
  }
  hotkeyLabel_ = CreateWindowExW(0, L"STATIC", L"Ctrl+Alt+Z", WS_CHILD | SS_CENTER,
                                 0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(IDC_HOTKEY_LABEL),
                                 GetModuleHandleW(nullptr), nullptr);

  const auto list = [this](UINT id, DWORD extraStyle) {
    HWND control = CreateWindowExW(0, L"LISTBOX", nullptr,
        WS_CHILD | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
            extraStyle, 0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
        GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, LB_SETITEMHEIGHT, 0, Scale(34));
    return control;
  };
  ruleList_ = list(IDC_RULE_LIST, LBS_NOTIFY | WS_TABSTOP);
  detailList_ = list(IDC_DETAIL_LIST, LBS_NOSEL);

  chkGlobalRc_ = check(L"", IDC_CHK_GLOBAL_RC);
  chkFullscreenDnd_ = check(L"", IDC_CHK_FULLSCREEN);
  chkBoss_ = check(L"", IDC_CHK_BOSS);
  chkBossMute_ = check(L"", IDC_CHK_BOSS_MUTE);
  chkStartup_ = check(L"", IDC_CHK_STARTUP);
  chkRestoreExit_ = check(L"", IDC_CHK_RESTORE_EXIT);
  chkElevated_ = check(L"", IDC_CHK_ELEVATED);

  inspExeEdit_ = CreateThemedEdit(hwnd_, nullptr, IDC_INSP_EXE, nullptr);
  inspDisplayEdit_ = CreateThemedEdit(hwnd_, nullptr, IDC_INSP_DISPLAY, nullptr);
  inspClassEdit_ = CreateThemedEdit(hwnd_, nullptr, IDC_INSP_CLASS, nullptr);
  inspTitleEdit_ = CreateThemedEdit(hwnd_, nullptr, IDC_INSP_TITLE, nullptr);
  inspChkEnabled_ = check(L"", IDC_INSP_CHK_ENABLED);
  inspChkMin_ = check(L"", IDC_INSP_CHK_MIN);
  inspChkClose_ = check(L"", IDC_INSP_CHK_CLOSE);
  inspChkWatch_ = check(L"", IDC_INSP_CHK_WATCH);
  inspChkMute_ = check(L"", IDC_INSP_CHK_MUTE);
  saveRuleBtn_ = button(L"", IDC_SAVE_RULE_BTN);
  deleteRuleBtn_ = button(L"", IDC_DELETE_RULE_BTN);
  applyNestPresetBtn_ = button(L"", IDC_APPLY_NEST_PRESET_BTN);

  UpdateFont();
  LocalizeControls();
  UpdatePageLayout();
  ShowWindow(hwnd_, SW_SHOW);
  UpdateWindow(hwnd_);
  InvalidateRect(hwnd_, nullptr, TRUE);
  PumpPendingPaint();
  RaiseToForeground();
  return true;
}

void SettingsWindow::LocalizeControls() {
  SetWindowTextW(languageBtn_, Tr(L"语言 / Language", L"Language"));
  for (UINT i = 0; i < navigation_.size(); ++i) {
    SetWindowTextW(navigation_[i], PageTitles()[i]);
  }
  SetWindowTextW(applyBtn_, Tr(L"重新读取配置", L"Reload settings"));
  SetWindowTextW(spyBtn_, Tr(L"选择窗口", L"Pick window"));
  SetWindowTextW(importBtn_, Tr(L"导入文件…", L"Import file…"));
  SetWindowTextW(addRuleBtn_, Tr(L"手动添加", L"Add manually"));
  SetWindowTextW(refreshAppsBtn_, Tr(L"刷新应用", L"Refresh apps"));
  SetWindowTextW(hotkeyBtn_, Tr(L"录制老板键", L"Record shortcut"));
  SetWindowTextW(chkGlobalRc_, Tr(L"右键点击最小化按钮时收纳", L"Right-click Minimize to send to the tray"));
  SetWindowTextW(chkFullscreenDnd_, Tr(L"前台应用全屏时暂停拦截", L"Pause interception while the foreground app is full screen"));
  SetWindowTextW(chkBoss_, Tr(L"启用老板键", L"Enable the hide shortcut"));
  SetWindowTextW(chkBossMute_, Tr(L"使用老板键收纳时静音", L"Mute apps hidden using the shortcut"));
  SetWindowTextW(chkStartup_, Tr(L"登录 Windows 时启动 TrayNest", L"Start TrayNest when you sign in to Windows"));
  SetWindowTextW(chkRestoreExit_, Tr(L"退出 TrayNest 时恢复所有已收纳窗口", L"Restore all tray windows when TrayNest exits"));
  SetWindowTextW(chkElevated_, Tr(L"登录时以管理员权限启动", L"Start as administrator at sign-in"));
  SetWindowTextW(inspChkEnabled_, Tr(L"启用规则", L"Enable rule"));
  SetWindowTextW(inspChkMin_, Tr(L"最小化时收纳", L"Send to tray on minimize"));
  SetWindowTextW(inspChkClose_, Tr(L"点击关闭按钮时收纳", L"Send to tray on close"));
  SetWindowTextW(inspChkWatch_, Tr(L"应用退出后自动重启", L"Restart app after it exits"));
  SetWindowTextW(inspChkMute_, Tr(L"收纳时静音", L"Mute while hidden"));
  SetWindowTextW(deleteRuleBtn_, Tr(L"删除规则", L"Delete rule"));
  SetWindowTextW(applyNestPresetBtn_, Tr(L"套用收纳设置", L"Apply tray preset"));
  SendMessageW(inspExeEdit_, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(Tr(L"例如 notepad.exe", L"e.g. notepad.exe")));
  SendMessageW(inspDisplayEdit_, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(Tr(L"可留空", L"Optional")));
  SendMessageW(inspClassEdit_, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(Tr(L"可留空", L"Optional")));
  SendMessageW(inspTitleEdit_, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(Tr(L"* 匹配任意标题", L"* matches any title")));
  UpdateInspectorAvailability();
}

void SettingsWindow::UpdateFont() {
  HFONT previous = uiFont_;
  uiFont_ = CreateFontW(-Scale(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  for (HWND child = GetWindow(hwnd_, GW_CHILD); child != nullptr;
       child = GetWindow(child, GW_HWNDNEXT)) {
    SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
  }
  for (HWND list : {ruleList_, detailList_}) {
    if (list != nullptr) {
      SendMessageW(list, LB_SETITEMHEIGHT, 0, Scale(34));
    }
  }
  if (previous != nullptr) {
    DeleteObject(previous);
  }
}

void SettingsWindow::Close() {
  if (hwnd_ != nullptr) {
    DestroyWindow(hwnd_);
  }
}

void SettingsWindow::OnPaint() {
  PAINTSTRUCT ps{};
  BeginPaint(hwnd_, &ps);
  const auto layout = ClientLayoutRect();
  const float width = static_cast<float>(layout.right);
  const float height = static_cast<float>(layout.bottom);
  const float left = static_cast<float>(kContentLeft);
  const float right = width - kContentPadding;
  const float contentWidth = right - left;
  const float footer = height - kFooterHeight;
  const auto palette = GetPalette();
  auto channel = [](BYTE value) { return static_cast<float>(value) / 255.0f; };
  auto color = [&](COLORREF value) {
    return D2D1::ColorF(channel(GetRValue(value)), channel(GetGValue(value)),
                        channel(GetBValue(value)), 1.0f);
  };
  auto text = [&](const wchar_t* value, float x, float y, float w, float h, float size,
                  COLORREF tone, bool bold = false) {
    const auto c = color(tone);
    d2d_.DrawText(value, x, y, w, h, size, c.r, c.g, c.b, c.a, bold);
  };
  auto divider = [&](float x, float y, float w) {
    const auto c = color(palette.border);
    DrawSectionDivider(d2d_, x, y, w, c.r, c.g, c.b, c.a);
  };

  d2d_.BeginDraw();
  const auto canvas = color(palette.canvas);
  d2d_.Clear(canvas.r, canvas.g, canvas.b, 1.0f);
  auto* target = d2d_.Target();
  if (target == nullptr) {
    EndPaint(hwnd_, &ps);
    return;
  }
  ComPtr<ID2D1SolidColorBrush> sidebar;
  if (SUCCEEDED(target->CreateSolidColorBrush(color(palette.cardSoft), sidebar.GetAddressOf()))) {
    target->FillRectangle({0, 0, static_cast<float>(kSidebarWidth), height}, sidebar.Get());
  }
  text(L"TrayNest", 24, 19, 138, 33, 22, palette.text1, true);
  text(PageTitles()[page_], left, 22, contentWidth, 40, 26, palette.text1, true);
  text(PageHints()[page_], left, 64, contentWidth, 44, 14, palette.text2);
  divider(left, 105, contentWidth);
  divider(left, footer, contentWidth);
  if (!status_[page_].empty()) {
    text(status_[page_].c_str(), left, footer + 9, contentWidth - 132, 42, 13, palette.text1);
  }

  if (page_ == 0) {
    text(Tr(L"应用列表", L"Applications"), left, 122, contentWidth - 136, 28, 16, palette.text1, true);
    RECT area{};
    OverviewContentRect(area);
    const float top = static_cast<float>(area.top);
    const float bottom = static_cast<float>(area.bottom);
    const int stride = kOverviewCardH + kOverviewCardGap;
    const int total = std::max(0, static_cast<int>(overviewCards_.size()) * stride - kOverviewCardGap);
    const int visible = std::max(0L, area.bottom - area.top);
    const int maxScroll = std::max(0, total - visible);
    overviewScrollPx_ = std::clamp(overviewScrollPx_, 0, maxScroll);
    target->PushAxisAlignedClip({left, top, right, bottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    if (overviewCards_.empty()) {
      text(Tr(L"当前没有可收纳的应用。打开一个应用后，点击「刷新应用」。", L"No eligible apps are open. Open an app and select Refresh apps."),
           left, top + 16, contentWidth, 56, 14, palette.text2);
    }
    for (int i = overviewScrollPx_ / stride; i < static_cast<int>(overviewCards_.size()); ++i) {
      const float y = top + static_cast<float>(i * stride - overviewScrollPx_);
      if (y >= bottom) {
        break;
      }
      const auto& card = overviewCards_[i];
      DrawOverviewAppCard(d2d_, left, y, contentWidth - (maxScroll > 0 ? 12 : 0),
                          static_cast<float>(kOverviewCardH), card.title.c_str(),
                          card.subtitle.c_str(), i == overviewHoverCard_, false,
                          card.kind == OverviewCardKind::EnableNest ? Tr(L"开启收纳", L"Enable") : Tr(L"关闭收纳", L"Disable"));
    }
    target->PopAxisAlignedClip();
    if (maxScroll > 0) {
      const float track = bottom - top;
      const float thumb = std::max(20.0f, track * track / static_cast<float>(total));
      const float offset = (track - thumb) * static_cast<float>(overviewScrollPx_) / maxScroll;
      const auto c = color(palette.border);
      DrawSidebarPill(d2d_, right - 5, top + offset, 4, thumb, c.r, c.g, c.b, 1);
    }
    text(overviewRunningLine_.c_str(), left, bottom + 8, contentWidth * 0.48f, 26, 13, palette.text2);
    text(overviewHiddenLine_.c_str(), left + contentWidth * 0.48f, bottom + 8,
         contentWidth * 0.52f, 26, 13, palette.text2);
  } else if (page_ == 1) {
    const float inspector = right - kInspectorWidth;
    text(Tr(L"规则列表", L"Rules"), left, kRulesTop, inspector - left - 18, 24, 15, palette.text1, true);
    text(draftRule_ ? Tr(L"新建规则", L"New rule") : Tr(L"规则详情", L"Rule details"), inspector, kRulesTop, kInspectorWidth,
         24, 15, palette.text1, true);
    if (!draftRule_ && selectedRuleIndex_ < 0) {
      text(Tr(L"暂无选中规则。请选择左侧项目，或点击「手动添加」。", L"Select a rule from the list or select Add manually."),
           inspector, kRulesTop + 28, kInspectorWidth, 52, 14, palette.text2);
    } else {
      const wchar_t* labels[] = {Tr(L"进程名", L"Process name"), Tr(L"显示名称", L"Display name"), Tr(L"窗口类名", L"Window class"), Tr(L"窗口标题", L"Window title")};
      for (int i = 0; i < 4; ++i) {
        text(labels[i], inspector, static_cast<float>(kRulesTop + 31 + i * 34), 102, 24, 13,
             palette.text2);
      }
    }
  }

  d2d_.EndDraw();
  EndPaint(hwnd_, &ps);
}

void SettingsWindow::OnMeasureControl(void* measureItemStruct) {
  auto* mis = reinterpret_cast<LPMEASUREITEMSTRUCT>(measureItemStruct);
  if (mis->CtlType == ODT_LISTBOX) {
    mis->itemHeight = 30;
  }
}

void SettingsWindow::OnDrawListRow(void* drawItemStruct, HFONT font) {
  auto* dis = reinterpret_cast<LPDRAWITEMSTRUCT>(drawItemStruct);
  const Palette p = GetPalette();
  const bool selected = (dis->itemState & ODS_SELECTED) != 0;
  const bool hasItem = dis->itemID != static_cast<UINT>(-1);

  RECT rc = dis->rcItem;
  HBRUSH bg = CreateSolidBrush(selected ? p.accentSoft : p.card);
  FillRect(dis->hDC, &rc, bg);
  DeleteObject(bg);

  if (!hasItem) {
    return;
  }
  const auto size = SendMessageW(dis->hwndItem, LB_GETTEXTLEN, dis->itemID, 0);
  if (size <= 0) {
    return;
  }
  std::wstring text(static_cast<std::size_t>(size + 1), L'\0');
  SendMessageW(dis->hwndItem, LB_GETTEXT, dis->itemID, reinterpret_cast<LPARAM>(text.data()));
  HGDIOBJ oldFont = SelectObject(dis->hDC, font != nullptr ? font : GetStockObject(DEFAULT_GUI_FONT));
  SetBkMode(dis->hDC, TRANSPARENT);
  SetTextColor(dis->hDC, selected ? RGB(20, 45, 90) : p.text1);
  if (selected) {
    RECT bar{rc.left, rc.top + 3, rc.left + 3, rc.bottom - 3};
    HBRUSH ab = CreateSolidBrush(p.accent);
    FillRect(dis->hDC, &bar, ab);
    DeleteObject(ab);
  }
  RECT tr{rc.left + 12, rc.top, rc.right - 8, rc.bottom};
  DrawTextW(dis->hDC, text.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                DT_NOPREFIX);
  SelectObject(dis->hDC, oldFont);
}

void SettingsWindow::OnDrawControl(void* drawItemStruct) {
  auto* dis = reinterpret_cast<LPDRAWITEMSTRUCT>(drawItemStruct);
  if (dis->CtlType == ODT_LISTBOX) {
    OnDrawListRow(drawItemStruct, uiFont_);
    return;
  }
  if (dis->CtlType != ODT_BUTTON) {
    return;
  }
  const Palette p = GetPalette();
  const UINT id = static_cast<UINT>(dis->CtlID);

  wchar_t label[256] = {};
  GetWindowTextW(dis->hwndItem, label, 256);
  const bool isToggle = IsToggleId(id);
  const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
  const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
  const bool navigation = id >= IDC_NAV_FIRST && id < IDC_NAV_FIRST + navigation_.size();
  const bool currentPage = navigation && id == IDC_NAV_FIRST + static_cast<UINT>(page_);
  RECT rc = dis->rcItem;
  HDC dc = dis->hDC;

  HGDIOBJ oldFont = SelectObject(dc, uiFont_ != nullptr ? uiFont_ : GetStockObject(DEFAULT_GUI_FONT));
  SetBkMode(dc, TRANSPARENT);

  if (isToggle) {
    // 勾选行:底色 + 圆角方框 + 文本。
    HBRUSH bg = CreateSolidBrush(p.card);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    const int box = Scale(18);
    const int by = (rc.top + rc.bottom - box) / 2;
    RECT boxRc{rc.left + Scale(8), by, rc.left + Scale(8) + box, by + box};
    const bool on = ToggleValue(id);
    HBRUSH boxBrush = CreateSolidBrush(on ? p.accent : RGB(248, 250, 253));
    HPEN boxPen = CreatePen(PS_SOLID, 1, on ? p.accent : p.border);
    HGDIOBJ oldB = SelectObject(dc, boxBrush);
    HGDIOBJ oldP = SelectObject(dc, boxPen);
    RoundRect(dc, boxRc.left, boxRc.top, boxRc.right, boxRc.bottom, 8, 8);
    SelectObject(dc, oldB);
    SelectObject(dc, oldP);
    DeleteObject(boxBrush);
    DeleteObject(boxPen);
    if (on) {
      HPEN wp2 = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
      oldP = SelectObject(dc, wp2);
      POINT chk[3] = {{boxRc.left + 5, boxRc.top + 11}, {boxRc.left + 9, boxRc.bottom - 6},
                      {boxRc.right - 5, boxRc.top + 6}};
      Polyline(dc, chk, 3);
      SelectObject(dc, oldP);
      DeleteObject(wp2);
    }
    SetTextColor(dc, pressed ? p.accent : p.text1);
    RECT tr{rc.left + Scale(38), rc.top, rc.right - Scale(4), rc.bottom};
    DrawTextW(dc, label, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (dis->itemState & ODS_FOCUS) {
      DrawFocusRect(dc, &rc);
    }
    SelectObject(dc, oldFont);
    return;
  }

  // 普通按钮:主 accent / 次描边,圆角由 RoundRect 一次成型。
  HBRUSH backdrop = CreateSolidBrush(navigation || id == IDC_LANGUAGE_BTN ? p.cardSoft : p.canvas);
  FillRect(dc, &rc, backdrop);
  DeleteObject(backdrop);
  const bool primary = IsPrimaryButtonId(id) && !disabled;
  COLORREF fill = primary
                      ? (pressed ? RGB(30, 90, 180) : RGB(37, 99, 235))
                      : (currentPage ? p.accentSoft : pressed ? p.hover : navigation ? p.cardSoft : p.card);
  HBRUSH br = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, primary || navigation ? fill : p.border);
  HGDIOBJ oldB = SelectObject(dc, br);
  HGDIOBJ oldP = SelectObject(dc, pen);
  RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, Scale(10), Scale(10));
  SelectObject(dc, oldB);
  SelectObject(dc, oldP);
  DeleteObject(br);
  DeleteObject(pen);
  SetTextColor(dc, primary ? RGB(255, 255, 255) : disabled ? p.text2 : p.text1);
  RECT labelRect = rc;
  if (navigation) {
    labelRect.left += Scale(14);
  }
  DrawTextW(dc, label, -1, &labelRect,
            (navigation ? DT_LEFT : DT_CENTER) | DT_VCENTER | DT_SINGLELINE |
                DT_END_ELLIPSIS | DT_NOPREFIX);
  if (dis->itemState & ODS_FOCUS) {
    InflateRect(&rc, -Scale(3), -Scale(3));
    DrawFocusRect(dc, &rc);
  }
  SelectObject(dc, oldFont);
}

LRESULT CALLBACK SettingsWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  SettingsWindow* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
    self = reinterpret_cast<SettingsWindow*>(cs->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    self->hwnd_ = hwnd;
    return DefWindowProcW(hwnd, msg, wp, lp);
  }
  self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_PAINT:
      if (self) {
        self->OnPaint();
      }
      return 0;
    case WM_SIZE:
      if (self) {
        const UINT w = LOWORD(lp);
        const UINT h = HIWORD(lp);
        self->d2d_.Resize(w, h);
        self->LayoutChrome();
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_GETMINMAXINFO:
      if (self != nullptr) {
        auto* info = reinterpret_cast<MINMAXINFO*>(lp);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
        info->ptMinTrackSize.x = std::min<LONG>(self->Scale(820),
                                               monitor.rcWork.right - monitor.rcWork.left);
        info->ptMinTrackSize.y = std::min<LONG>(self->Scale(650),
                                               monitor.rcWork.bottom - monitor.rcWork.top);
      }
      return 0;
    case WM_DPICHANGED:
      if (self != nullptr) {
        self->dpi_ = HIWORD(wp);
        self->d2d_.SetDpi(self->dpi_);
        self->UpdateFont();
        const auto* suggested = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
      }
      return 0;
    case WM_SYSCOMMAND:
      if (self != nullptr && (wp & 0xFFF0) == SC_MINIMIZE) {
        if (self->inTray_) {
          return 0;
        }
        self->trayPlacement_ = WINDOWPLACEMENT{sizeof(WINDOWPLACEMENT)};
        if (GetWindowPlacement(hwnd, &self->trayPlacement_)) {
          self->inTray_ = true;
          if (self->minimizeHandler_ && self->minimizeHandler_()) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
          }
          self->inTray_ = false;
        }
      }
      break;
    case WM_CLOSE:
      if (self != nullptr) {
        self->Close();
      }
      return 0;
    case WM_LBUTTONUP:
      if (self) {
        const int x = MulDiv(GET_X_LPARAM(lp), 96, static_cast<int>(self->dpi_));
        const int y = MulDiv(GET_Y_LPARAM(lp), 96, static_cast<int>(self->dpi_));
        if (self->page_ == 0) {
          const int card = self->HitTestOverviewCard(x, y);
          if (card >= 0) {
            self->TriggerOverviewCard(card);
            return 0;
          }
        }
      }
      return 0;
    case WM_MOUSEMOVE:
      if (self != nullptr && self->page_ == 0) {
        const int x = MulDiv(GET_X_LPARAM(lp), 96, static_cast<int>(self->dpi_));
        const int y = MulDiv(GET_Y_LPARAM(lp), 96, static_cast<int>(self->dpi_));
        const int card = self->HitTestOverviewCard(x, y);
        if (card != self->overviewHoverCard_) {
          self->overviewHoverCard_ = card;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        TrackMouseEvent(&tme);
      }
      return 0;
    case WM_MOUSELEAVE:
      if (self != nullptr && self->overviewHoverCard_ != -1) {
        self->overviewHoverCard_ = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_MOUSEWHEEL:
      if (self != nullptr && self->page_ == 0 && !self->overviewCards_.empty()) {
        RECT area{};
        self->OverviewContentRect(area);
        const int delta = GET_WHEEL_DELTA_WPARAM(wp);
        const int stride = kOverviewCardH + kOverviewCardGap;
        const int totalH = static_cast<int>(self->overviewCards_.size()) * stride - kOverviewCardGap;
        const int viewH = area.bottom - area.top;
        const int maxScroll = std::max(0, totalH - viewH);
        self->overviewScrollPx_ -= (delta / WHEEL_DELTA) * (stride / 2);
        if (self->overviewScrollPx_ < 0) {
          self->overviewScrollPx_ = 0;
        }
        if (self->overviewScrollPx_ > maxScroll) {
          self->overviewScrollPx_ = maxScroll;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      break;
    case WM_COMMAND:
      if (self != nullptr) {
        const UINT id = LOWORD(wp);
        const UINT code = HIWORD(wp);
        if (id == IDC_RULE_LIST && code == LBN_SELCHANGE) {
          const int sel = static_cast<int>(SendMessageW(self->ruleList_, LB_GETCURSEL, 0, 0));
          if (sel >= 0) {
            self->SetStatus({});
            self->FocusRuleIndex(sel);
          }
          return 0;
        }
        // ownerdraw 勾选:点击先翻转内部状态,再回调。
        auto toggle = [&](SettingsGlobalToggle which, UINT chkId) {
          const bool on = !self->ToggleValue(chkId);
          self->SetToggleValue(chkId, on);
          if (self->globalToggleHandler_) {
            self->globalToggleHandler_(which, on);
          }
        };
        if (code == BN_CLICKED) {
          if (id == IDC_APPLY_BTN && self->applyHandler_) {
            self->applyHandler_();
            return 0;
          }
          if (id >= IDC_NAV_FIRST && id < IDC_NAV_FIRST + self->navigation_.size()) {
            self->SetActivePage(static_cast<int>(id - IDC_NAV_FIRST));
            return 0;
          }
          if (id == IDC_REFRESH_APPS_BTN && self->refreshAppsHandler_) {
            self->refreshAppsHandler_();
            return 0;
          }
          if (id == IDC_SPY_BTN && self->windowPickedHandler_) {
            self->SetStatus(Tr(L"点击要识别的应用窗口，按 Esc 取消。", L"Click the app window to identify it, or press Esc to cancel."));
            self->windowSpy_.BeginPick(self->hwnd_, [self](HWND picked) {
              self->windowPickedHandler_(picked);
            });
            return 0;
          }
          if (id == IDC_IMPORT_AHK_BTN && self->importAhkHandler_) {
            self->importAhkHandler_();
            return 0;
          }
          if (id == IDC_ADD_RULE_BTN) {
            self->BeginRuleDraft();
            return 0;
          }
          if (id == IDC_LANGUAGE_BTN) {
            self->ShowLanguageMenu();
            return 0;
          }
          if (id == IDC_HOTKEY_BTN) {
            self->recordingHotkey_ = true;
            if (self->hotkeyLabel_ != nullptr) {
              SetWindowTextW(self->hotkeyLabel_, Tr(L"请按下快捷键...", L"Press a shortcut…"));
            }
            SetFocus(hwnd);
            return 0;
          }
          if (id == IDC_SAVE_RULE_BTN && self->saveRuleHandler_) {
            self->saveRuleHandler_();
            return 0;
          }
          if (id == IDC_DELETE_RULE_BTN && self->deleteRuleHandler_) {
            self->deleteRuleHandler_();
            return 0;
          }
          if (id == IDC_APPLY_NEST_PRESET_BTN && self->applyNestPresetHandler_) {
            self->applyNestPresetHandler_();
            return 0;
          }
          if (id == IDC_CHK_GLOBAL_RC) {
            toggle(SettingsGlobalToggle::GlobalRightClickMin, id);
            return 0;
          }
          if (id == IDC_CHK_FULLSCREEN) {
            toggle(SettingsGlobalToggle::RespectFullscreenDnd, id);
            return 0;
          }
          if (id == IDC_CHK_BOSS) {
            toggle(SettingsGlobalToggle::EnableBossKey, id);
            return 0;
          }
          if (id == IDC_CHK_BOSS_MUTE) {
            toggle(SettingsGlobalToggle::BossKeyMute, id);
            return 0;
          }
          if (id == IDC_CHK_STARTUP) {
            toggle(SettingsGlobalToggle::LaunchAtStartup, id);
            return 0;
          }
          if (id == IDC_CHK_RESTORE_EXIT) {
            toggle(SettingsGlobalToggle::RestoreAllOnExit, id);
            return 0;
          }
          if (id == IDC_CHK_ELEVATED) {
            toggle(SettingsGlobalToggle::RunElevatedTask, id);
            return 0;
          }
          if (self->IsToggleId(id)) {
            // 规则检查器勾选:只翻转状态,保存时由 ReadRuleInspector 读取。
            self->SetToggleValue(id, !self->ToggleValue(id));
            return 0;
          }
        }
      }
      break;
    case WM_DRAWITEM:
      if (self) {
        self->OnDrawControl(reinterpret_cast<LPDRAWITEMSTRUCT>(lp));
      }
      return 0;
    case WM_MEASUREITEM:
      if (self) {
        self->OnMeasureControl(reinterpret_cast<LPMEASUREITEMSTRUCT>(lp));
      }
      return TRUE;
    case WM_APP + 188:
      if (self != nullptr) {
        self->FocusRuleIndex(static_cast<int>(wp));
        return 0;
      }
      break;
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN:
      if (self != nullptr && self->recordingHotkey_) {
        const int vk = static_cast<int>(wp);
        if (vk == VK_ESCAPE) {
          self->recordingHotkey_ = false;
          self->SetBossKeyDisplay(self->bossKeyDisplay_);
          return 0;
        }
        if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) {
          return 0;
        }
        const RecordedHotkey hk = HotkeyFromLastMessage(wp);
        self->recordingHotkey_ = false;
        if (self->hotkeyLabel_ != nullptr) {
          SetWindowTextW(self->hotkeyLabel_, hk.display.c_str());
        }
        if (self->bossKeyRecordedHandler_) {
          self->bossKeyRecordedHandler_(hk);
        }
        return 0;
      }
      if (wp == VK_ESCAPE && self) {
        self->Close();
        return 0;
      }
      if (wp == VK_TAB && self) {
        self->SetActivePage((self->page_ + 1) % 5);
        return 0;
      }
      break;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORSTATIC: {
      HDC hdc = reinterpret_cast<HDC>(wp);
      SetBkColor(hdc, RGB(255, 255, 255));
      SetTextColor(hdc, RGB(20, 24, 30));
      static HBRUSH lightBrush = CreateSolidBrush(RGB(255, 255, 255));
      return reinterpret_cast<LRESULT>(lightBrush);
    }
    case WM_DESTROY:
      if (self) {
        self->windowSpy_.Cancel();
        self->d2d_.Shutdown();
        self->hwnd_ = nullptr;
        self->inTray_ = false;
        self->trayPlacement_ = {};
        self->selectedRuleIndex_ = -1;
        self->draftRule_ = false;
        self->recordingHotkey_ = false;
        self->status_ = {};
        self->applyBtn_ = nullptr;
        self->spyBtn_ = nullptr;
        self->importBtn_ = nullptr;
        self->addRuleBtn_ = nullptr;
        self->languageBtn_ = nullptr;
        self->hotkeyBtn_ = nullptr;
        self->hotkeyLabel_ = nullptr;
        self->refreshAppsBtn_ = nullptr;
        self->ruleList_ = nullptr;
        self->detailList_ = nullptr;
        self->chkGlobalRc_ = nullptr;
        self->chkFullscreenDnd_ = nullptr;
        self->chkBoss_ = nullptr;
        self->chkBossMute_ = nullptr;
        self->chkStartup_ = nullptr;
        self->chkRestoreExit_ = nullptr;
        self->chkElevated_ = nullptr;
        self->inspDisplayEdit_ = nullptr;
        self->inspExeEdit_ = nullptr;
        self->inspClassEdit_ = nullptr;
        self->inspTitleEdit_ = nullptr;
        self->inspChkEnabled_ = nullptr;
        self->inspChkMin_ = nullptr;
        self->inspChkClose_ = nullptr;
        self->inspChkWatch_ = nullptr;
        self->inspChkMute_ = nullptr;
        self->saveRuleBtn_ = nullptr;
        self->deleteRuleBtn_ = nullptr;
        self->applyNestPresetBtn_ = nullptr;
        self->navigation_ = {};
        self->toggleState_.clear();
        if (self->uiFont_ != nullptr) {
          DeleteObject(self->uiFont_);
          self->uiFont_ = nullptr;
        }
        if (self->closeHandler_) {
          self->closeHandler_();
        }
      }
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace traynest::ui
#include "core/paths.hpp"
#include "rules/config_store.hpp"
#include "ui/language.hpp"
#include <shellapi.h>
#include "test_macros.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <vector>

void RegisterM6SettingsTests() { (void)TestRegistry(); }

namespace {

std::filesystem::path Exe(const wchar_t* n) { return std::filesystem::path(L"build") / n; }

bool Spawn(const std::filesystem::path& exe, const std::wstring& args, PROCESS_INFORMATION* pi) {
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(L'\0');
  return CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, pi) !=
         FALSE;
}

void RunTrayNestCli(const std::wstring& args) {
  PROCESS_INFORMATION pi{};
  if (!Spawn(Exe(L"TrayNest.exe"), args, &pi)) {
    return;
  }
  WaitForSingleObject(pi.hProcess, 10000);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
}

void StopExistingDaemon() {
  for (int attempt = 0; attempt < 25; ++attempt) {
    HWND sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
    if (sink == nullptr) {
      break;
    }
    RunTrayNestCli(L"--exit");
    Sleep(200);
    sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
    if (sink != nullptr) {
      DWORD pid = 0;
      GetWindowThreadProcessId(sink, &pid);
      HANDLE proc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
      if (proc != nullptr) {
        TerminateProcess(proc, 0);
        CloseHandle(proc);
      }
      Sleep(200);
    }
  }
  Sleep(200);
}

}  // namespace

TRAYNEST_TEST(M6SettingsFivePagesOpenClose) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"--silent", &guard));
  Sleep(2000);

  RunTrayNestCli(L"--settings");
  HWND settings = nullptr;
  for (int i = 0; i < 40; ++i) {
    settings = FindWindowW(L"TrayNestSettingsWindow", nullptr);
    if (settings != nullptr) {
      break;
    }
    Sleep(100);
  }
  TRAYNEST_ASSERT(settings != nullptr);

  HWND edit = FindWindowExW(settings, nullptr, L"EDIT", nullptr);
  TRAYNEST_ASSERT(edit != nullptr);

  SendMessageW(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"中文规则 TrayNest 测试"));
  wchar_t readBack[128]{};
  SendMessageW(edit, WM_GETTEXT, std::size(readBack), reinterpret_cast<LPARAM>(readBack));
  TRAYNEST_ASSERT(wcsstr(readBack, L"中文") != nullptr);

  for (HWND child = nullptr; (child = FindWindowExW(settings, child, L"BUTTON", nullptr)) != nullptr;) {
    wchar_t label[64]{};
    GetWindowTextW(child, label, 64);
    if (wcsstr(label, L"外观") != nullptr) {
      SendMessageW(child, BM_CLICK, 0, 0);
      Sleep(120);
      break;
    }
  }

  for (int p = 0; p < 5; ++p) {
    PostMessageW(settings, WM_COMMAND, MAKEWPARAM(3100 + p, BN_CLICKED), 0);
    Sleep(80);
  }

  PostMessageW(settings, WM_KEYDOWN, VK_ESCAPE, 0);
  PostMessageW(settings, WM_KEYUP, VK_ESCAPE, 0);
  Sleep(500);

  HWND leftover = FindWindowW(L"TrayNestSettingsWindow", nullptr);
  if (leftover != nullptr) {
    DWORD lpid = 0;
    GetWindowThreadProcessId(leftover, &lpid);
    wchar_t dbg[256];
    wsprintfW(dbg, L"DEBUG leftover settings hwnd=0x%p pid=%lu guard=%lu\n", leftover, lpid,
              guard.dwProcessId);
    OutputDebugStringW(dbg);
    fwprintf(stderr, L"[diag] leftover settings hwnd=0x%p pid=%lu daemon_pid=%lu\n", leftover, lpid,
             guard.dwProcessId);
  }
  TRAYNEST_ASSERT(leftover == nullptr);

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M6OverviewShowsOneClickQuickStart) {
  StopExistingDaemon();
  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"", &guard));
  Sleep(2000);
  HWND settings = FindWindowW(L"TrayNestSettingsWindow", nullptr);
  for (int i = 0; i < 40 && settings == nullptr; ++i) {
    Sleep(100);
    settings = FindWindowW(L"TrayNestSettingsWindow", nullptr);
  }
  TRAYNEST_ASSERT(settings != nullptr);
  HWND protectFg = GetDlgItem(settings, 3042);
  TRAYNEST_ASSERT(protectFg == nullptr);
  TRAYNEST_ASSERT(IsWindowVisible(GetDlgItem(settings, 3044)));
  auto command = [&](int id) {
    SendMessageW(settings, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), 0);
  };
  command(3101);  // Applications page
  command(3005);  // Manual add
  HWND exeEdit = GetDlgItem(settings, 3031);
  TRAYNEST_ASSERT(IsWindowVisible(exeEdit) && IsWindowEnabled(exeEdit));

  command(3039);  // Empty draft stays open
  TRAYNEST_ASSERT(IsWindowEnabled(exeEdit));
  SendMessageW(exeEdit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"TrayNestTestManual.exe"));
  SendMessageW(GetDlgItem(settings, 3030), WM_SETTEXT, 0,
               reinterpret_cast<LPARAM>(L"手动添加验证"));
  command(3038);  // Mute on hide
  command(3039);  // Save
  const auto paths = traynest::ResolvePathContext(traynest::ConfigLocationMode::Auto);
  const auto loaded = traynest::ConfigStore(paths.configFile).Load();
  bool found = false;
  for (const auto& rule : loaded.config.rules) {
    if (rule.match.exeName == "TrayNestTestManual.exe") {
      found = rule.displayName == "手动添加验证" && rule.behavior.interceptMinimize &&
              rule.behavior.interceptClose && rule.behavior.muteWhenInTray;
    }
  }
  TRAYNEST_ASSERT(found);
  PostMessageW(settings, WM_KEYDOWN, VK_ESCAPE, 0);
  Sleep(400);
  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 12000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
}

TRAYNEST_TEST(M6LanguageUsesDisplayLanguageAndOverride) {
  using traynest::ui::kLanguages;
  using traynest::ui::ResolveLanguage;
  const auto traditional = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_HONGKONG);
  const auto german = MAKELANGID(LANG_GERMAN, SUBLANG_GERMAN);
  TRAYNEST_ASSERT(std::string_view(kLanguages[ResolveLanguage("auto", traditional)].code) == "zh-TW");
  TRAYNEST_ASSERT(std::string_view(kLanguages[ResolveLanguage("auto", german)].code) == "de");
  TRAYNEST_ASSERT(std::string_view(kLanguages[ResolveLanguage("auto", LANG_HINDI)].code) == "en");
  TRAYNEST_ASSERT(std::string_view(kLanguages[ResolveLanguage("en-US", traditional)].code) == "en");
  for (std::size_t i = 1; i < kLanguages.size(); ++i) {
    TRAYNEST_ASSERT(ResolveLanguage(kLanguages[i].code, german) == i);
    traynest::ui::SetLanguage(kLanguages[i].code);
    const std::wstring title = traynest::ui::Tr(L"跟随系统", L"Follow Windows");
    TRAYNEST_ASSERT((title == L"Follow Windows") == (i == 2));
  }
}

TRAYNEST_TEST(M6SettingsCaptionMinimizeAndTrayRestore) {
  StopExistingDaemon();
  const auto paths = traynest::ResolvePathContext(traynest::ConfigLocationMode::Auto);
  traynest::ConfigStore store(paths.configFile);
  const auto previous = store.Load().config;
  auto config = previous;
  config.global.language = "fr";
  config.global.showMasterTrayIcon = false;
  config.global.masterLeftClickAction = "QuickSwitcher";
  TRAYNEST_ASSERT(store.Save(config));

  PROCESS_INFORMATION guard{};
  TRAYNEST_ASSERT(Spawn(Exe(L"TrayNest.exe"), L"", &guard));
  HWND settings = nullptr;
  for (int i = 0; i < 40; ++i) {
    Sleep(100);
    settings = FindWindowW(L"TrayNestSettingsWindow", L"TrayNest");
    if (settings != nullptr && IsWindowVisible(settings)) {
      break;
    }
  }
  TRAYNEST_ASSERT(settings != nullptr && IsWindowVisible(settings));
  wchar_t languageLabel[64]{};
  SendMessageW(GetDlgItem(settings, 3006), WM_GETTEXT, std::size(languageLabel),
               reinterpret_cast<LPARAM>(languageLabel));
  TRAYNEST_ASSERT(std::wstring(languageLabel) == L"Langue / Language");
  SendMessageW(settings, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
  TRAYNEST_ASSERT(IsZoomed(settings));
  SendMessageW(settings, WM_SYSCOMMAND, SC_MINIMIZE, 0);
  TRAYNEST_ASSERT(!IsWindowVisible(settings) && !IsIconic(settings));

  const HWND sink = FindWindowW(traynest::SinkClassName().c_str(), nullptr);
  NOTIFYICONIDENTIFIER master{sizeof(master), sink, 1};
  RECT bounds{};
  TRAYNEST_ASSERT(SUCCEEDED(Shell_NotifyIconGetRect(&master, &bounds)));
  const UINT callback = RegisterWindowMessageW(L"TrayNestShellNotify");
  SendMessageW(sink, callback, MAKEWPARAM(bounds.left, bounds.top), MAKELPARAM(NIN_SELECT, 1));
  for (int i = 0; i < 25 && (!IsWindowVisible(settings) || !IsZoomed(settings)); ++i) {
    Sleep(40);
  }
  TRAYNEST_ASSERT(IsWindowVisible(settings));
  TRAYNEST_ASSERT(IsZoomed(settings));

  StopExistingDaemon();
  WaitForSingleObject(guard.hProcess, 8000);
  CloseHandle(guard.hThread);
  CloseHandle(guard.hProcess);
  TRAYNEST_ASSERT(store.Save(previous));
}

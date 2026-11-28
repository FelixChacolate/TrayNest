#include "test_macros.hpp"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <functional>
#include <vector>

std::vector<std::pair<const char*, std::function<void()>>>& TestRegistry() {
  static std::vector<std::pair<const char*, std::function<void()>>> r;
  return r;
}

void RegisterJsonTests();
void RegisterRuleMatcherTests();
void RegisterConfigStoreTests();
void RegisterE2eWindowTests();
void RegisterM3IntegrationTests();
void RegisterM3TaskbarTests();
void RegisterWatchdogTests();
void RegisterM4CloseTests();
void RegisterM4DragAwayTests();
void RegisterM4GlobalMinimizeTests();
void RegisterM4PerfTests();
void RegisterM5WatchdogTests();
void RegisterM5StartupHideTests();
void RegisterM6HotkeyTests();
void RegisterM6HotReloadTests();
void RegisterGuiLaunchTests();
void RegisterStartupTests();
void RegisterVirtualDesktopTests();
void RegisterMemoryTrimUnitTests();
void RegisterM6SettingsTests();
void RegisterM6QuickSwitcherTests();
void RegisterM6WindowSpyTests();
void RegisterM6MemoryTests();
void RegisterM6ImportTests();
void RegisterM7ZeroDepsTests();
void RegisterM7IntegrationTests();

int main(int argc, char** argv) {
  // 配置隔离:全部 E2E/单元用例把 config/hidden_state/logs 重定向到
  // build\testdata\,禁止再读写 %APPDATA%\TrayNest 的真实用户配置
  // (历史事故:m6-hot-reload-probe 同 id 规则在用户 config.json 里叠了 8 份)。
  // 子进程 TrayNest.exe 通过环境继承自动落入同一隔离目录。
  {
    wchar_t exe[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH) > 0) {
      const auto testdata = std::filesystem::path(exe).parent_path() / L"testdata" /
                            std::to_wstring(GetCurrentProcessId());
      std::filesystem::create_directories(testdata);
      _wputenv_s(L"TRAYNEST_CONFIG_DIR", testdata.c_str());
    }
  }

  RegisterJsonTests();
  RegisterRuleMatcherTests();
  RegisterConfigStoreTests();
  RegisterE2eWindowTests();
  RegisterM3IntegrationTests();
  RegisterWatchdogTests();
  RegisterM4PerfTests();
  RegisterM4DragAwayTests();
  RegisterM4GlobalMinimizeTests();
  RegisterM5WatchdogTests();
  RegisterM5StartupHideTests();
  RegisterStartupTests();
  RegisterVirtualDesktopTests();
  RegisterMemoryTrimUnitTests();
  RegisterM6SettingsTests();
  RegisterM6QuickSwitcherTests();
  RegisterM6WindowSpyTests();
  RegisterM6MemoryTests();
  RegisterM6ImportTests();
  RegisterM6HotkeyTests();
  RegisterM6HotReloadTests();
  RegisterGuiLaunchTests();
  RegisterM7ZeroDepsTests();
  RegisterM7IntegrationTests();
  RegisterM3TaskbarTests();
  RegisterM4CloseTests();

  int failed = 0;
  int ran = 0;
  for (const auto& [name, fn] : TestRegistry()) {
    bool selected = argc <= 1;
    for (int i = 1; i < argc; ++i) {
      selected |= std::string_view(name).find(argv[i]) != std::string_view::npos;
    }
    if (!selected) {
      continue;
    }
    ++ran;
    try {
      fn();
      std::printf("[ OK ] %s\n", name);
    } catch (const std::exception& ex) {
      ++failed;
      std::fprintf(stderr, "[FAIL] %s: %s\n", name, ex.what());
    }
  }
  std::printf("\nRan %d tests, %d failed.\n", ran, failed);
  return failed == 0 ? 0 : 1;
}
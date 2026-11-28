#include "test_macros.hpp"

#include <windows.h>

#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "features/startup.hpp"

void RegisterStartupTests() { (void)TestRegistry(); }

TRAYNEST_TEST(SetLaunchAtStartupRoundTrip) {
  wchar_t path[MAX_PATH]{};
  TRAYNEST_ASSERT(GetModuleFileNameW(nullptr, path, MAX_PATH) != 0);
  constexpr wchar_t name[] = L"TrayNestRegistrySmokeTest";
  struct Cleanup {
    const wchar_t* name;
    ~Cleanup() { traynest::SetLaunchAtStartup(false, L"", name); }
  } cleanup{name};
  TRAYNEST_ASSERT(traynest::SetLaunchAtStartup(false, path, name));
  const std::wstring unicodePath = L"C:\\示例 目录\\TrayNest.exe";
  TRAYNEST_ASSERT(traynest::SetLaunchAtStartup(true, unicodePath, name));
  HKEY key = nullptr;
  wchar_t value[MAX_PATH * 2]{};
  TRAYNEST_ASSERT(RegOpenKeyExW(HKEY_CURRENT_USER,
                          L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ,
                          &key) == ERROR_SUCCESS);
  DWORD sz = sizeof(value);
  TRAYNEST_ASSERT(RegQueryValueExW(key, name, nullptr, nullptr, reinterpret_cast<BYTE*>(value),
                            &sz) == ERROR_SUCCESS);
  RegCloseKey(key);
  TRAYNEST_ASSERT(std::wstring(value) == L"\"" + unicodePath + L"\" --silent");
  TRAYNEST_ASSERT(traynest::SetLaunchAtStartup(false, unicodePath, name));
  TRAYNEST_ASSERT(traynest::SetLaunchAtStartup(false, unicodePath, name));
}

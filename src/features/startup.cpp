#include "features/startup.hpp"

#include "core/logger.hpp"
#include "core/raii.hpp"

#include <filesystem>
#include <sddl.h>
#include <taskschd.h>
#include <vector>

namespace traynest {
namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
using UniqueRegKey = std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&RegCloseKey)>;
using Bstr = std::unique_ptr<wchar_t, decltype(&SysFreeString)>;

Bstr MakeBstr(const std::wstring& value) {
  return Bstr(SysAllocStringLen(value.data(), static_cast<UINT>(value.size())), SysFreeString);
}

std::wstring CurrentUserSid() {
  HANDLE rawToken = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &rawToken)) {
    return {};
  }
  const auto token = MakeUniqueHandle(rawToken);
  DWORD bytes = 0;
  GetTokenInformation(token.get(), TokenUser, nullptr, 0, &bytes);
  std::vector<BYTE> buffer(bytes);
  if (bytes == 0 || !GetTokenInformation(token.get(), TokenUser, buffer.data(), bytes, &bytes)) {
    return {};
  }
  const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer.data());
  wchar_t* rawSid = nullptr;
  if (!ConvertSidToStringSidW(user->User.Sid, &rawSid)) {
    return {};
  }
  const std::unique_ptr<wchar_t, decltype(&LocalFree)> sid(rawSid, LocalFree);
  return sid.get();
}

std::wstring EscapeXml(std::wstring_view value) {
  std::wstring result;
  for (const wchar_t ch : value) {
    switch (ch) {
      case L'&': result += L"&amp;"; break;
      case L'<': result += L"&lt;"; break;
      case L'>': result += L"&gt;"; break;
      default: result += ch; break;
    }
  }
  return result;
}

HRESULT SyncTask(bool enabled, const std::wstring& exePath) {
  ComPtr<ITaskService> service;
  HRESULT hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(service.GetAddressOf()));
  if (FAILED(hr)) {
    return hr;
  }
  VARIANT empty{};
  hr = service->Connect(empty, empty, empty, empty);
  if (FAILED(hr)) {
    return hr;
  }
  ComPtr<ITaskFolder> root;
  hr = service->GetFolder(MakeBstr(L"\\").get(), root.GetAddressOf());
  if (FAILED(hr)) {
    return hr;
  }
  const auto name = MakeBstr(L"TrayNestElevated");
  if (!enabled) {
    hr = root->DeleteTask(name.get(), 0);
    return hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ? S_OK : hr;
  }
  const std::wstring sid = CurrentUserSid();
  if (sid.empty()) {
    return E_FAIL;
  }

  const std::wstring xml =
      L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
      L"<Triggers><LogonTrigger><Enabled>true</Enabled><UserId>" + sid +
      L"</UserId></LogonTrigger></Triggers>"
      L"<Principals><Principal id=\"User\"><UserId>" + sid +
      L"</UserId><LogonType>InteractiveToken</LogonType>"
      L"<RunLevel>HighestAvailable</RunLevel></Principal></Principals>"
      L"<Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
      L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
      L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
      L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit></Settings>"
      L"<Actions Context=\"User\"><Exec><Command>" + EscapeXml(exePath) +
      L"</Command><Arguments>--silent</Arguments><WorkingDirectory>" +
      EscapeXml(std::filesystem::path(exePath).parent_path().native()) +
      L"</WorkingDirectory></Exec></Actions></Task>";
  const auto userId = MakeBstr(sid);
  VARIANT user{};
  user.vt = VT_BSTR;
  user.bstrVal = userId.get();
  ComPtr<IRegisteredTask> task;
  return root->RegisterTask(name.get(), MakeBstr(xml).get(), TASK_CREATE_OR_UPDATE, user, empty,
                            TASK_LOGON_INTERACTIVE_TOKEN, empty, task.GetAddressOf());
}

}  // namespace

bool SetLaunchAtStartup(bool enabled, const std::wstring& exePath, const wchar_t* name) {
  HKEY rawKey = nullptr;
  LONG rc;
  if (enabled) {
    rc = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                         &rawKey, nullptr);
  } else {
    rc = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &rawKey);
  }
  if (rc != ERROR_SUCCESS) {
    return !enabled && rc == ERROR_FILE_NOT_FOUND;
  }
  const UniqueRegKey key(rawKey, RegCloseKey);
  if (!enabled) {
    rc = RegDeleteValueW(key.get(), name);
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
  }
  const std::wstring value = L"\"" + exePath + L"\" --silent";
  return RegSetValueExW(key.get(), name, 0, REG_SZ,
                        reinterpret_cast<const BYTE*>(value.c_str()),
                        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool SyncElevatedStartupTask(bool enabled, const std::wstring& exePath) {
  const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE) {
    return false;
  }
  const HRESULT result = SyncTask(enabled, exePath);
  if (SUCCEEDED(initialized)) {
    CoUninitialize();
  }
  if (FAILED(result)) {
    Logger::Instance().Warn("Task Scheduler startup registration failed: " +
                            std::to_string(static_cast<unsigned long>(result)));
  }
  return SUCCEEDED(result);
}

}  // namespace traynest

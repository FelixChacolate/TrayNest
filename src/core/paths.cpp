#include "core/paths.hpp"

#include "core/strings.hpp"

#include <ShlObj.h>
#include <objbase.h>
#include <windows.h>

#include <fstream>
#include <vector>

namespace traynest {
namespace {

std::filesystem::path GetModuleDirectory() {
  std::vector<wchar_t> buf(MAX_PATH, L'\0');
  DWORD len = 0;
  while (true) {
    len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (len == 0) {
      return {};
    }
    if (len < buf.size()) {
      break;
    }
    buf.resize(buf.size() * 2);
  }
  return std::filesystem::path(buf.data()).parent_path();
}

std::filesystem::path GetAppDataTrayNestDir() {
  wchar_t* wide = nullptr;
  if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &wide))) {
    return {};
  }
  std::filesystem::path dir(wide);
  CoTaskMemFree(wide);
  dir /= L"TrayNest";
  return dir;
}

bool IsPortableCandidate(const std::filesystem::path& exeDir) {
  std::error_code ec;
  if (std::filesystem::exists(exeDir / "portable.flag", ec)) {
    return true;
  }
  if (std::filesystem::exists(exeDir / "config.json", ec)) {
    return true;
  }
  return false;
}

}  // namespace

PathContext ResolvePathContext(ConfigLocationMode mode) {
  PathContext ctx;
  ctx.exeDir = GetModuleDirectory();

  // 环境变量强制覆盖:自动化测试用它把 config/hidden_state/logs 隔离到
  // build\testdata\,禁止 E2E 再污染 %APPDATA%\TrayNest 的真实用户配置。
  {
    wchar_t buf[1024]{};
    const DWORD n = GetEnvironmentVariableW(L"TRAYNEST_CONFIG_DIR", buf, 1024);
    if (n > 0 && n < 1024) {
      ctx.configDir = std::filesystem::path(buf);
      std::error_code ec;
      std::filesystem::create_directories(ctx.configDir, ec);
      ctx.portable = false;
      ctx.configFile = ctx.configDir / "config.json";
      ctx.hiddenStateFile = ctx.configDir / "hidden_state.json";
      ctx.logDir = ctx.configDir / "logs";
      return ctx;
    }
  }

  bool portable = false;
  if (mode == ConfigLocationMode::Portable) {
    portable = true;
  } else if (mode == ConfigLocationMode::AppData) {
    portable = false;
  } else {
    portable = IsPortableCandidate(ctx.exeDir);
  }
  ctx.portable = portable;

  if (portable) {
    ctx.configDir = ctx.exeDir;
  } else {
    ctx.configDir = GetAppDataTrayNestDir();
    std::error_code ec;
    std::filesystem::create_directories(ctx.configDir, ec);
  }

  ctx.configFile = ctx.configDir / "config.json";
  ctx.hiddenStateFile = ctx.configDir / "hidden_state.json";
  ctx.logDir = ctx.configDir / "logs";
  return ctx;
}

const std::wstring& InstanceNamespaceSuffix() {
  static const std::wstring suffix = [] {
    wchar_t buf[1024]{};
    const DWORD n = GetEnvironmentVariableW(L"TRAYNEST_CONFIG_DIR", buf, 1024);
    return (n > 0 && n < 1024) ? std::wstring(L"Test") : std::wstring();
  }();
  return suffix;
}

std::wstring SinkClassName() { return L"TrayNestMessageSink" + InstanceNamespaceSuffix(); }

bool AtomicWriteFileUtf8(const std::filesystem::path& target,
                         std::string_view content) {
  std::error_code ec;
  const auto parent = target.parent_path();
  if (!parent.empty()) {
    std::filesystem::create_directories(parent, ec);
    if (ec) {
      return false;
    }
  }

  const std::wstring widePath = target.wstring();
  const std::wstring tmpPath = widePath + L".tmp";

  {
    HANDLE h = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
      return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(h, content.data(), static_cast<DWORD>(content.size()),
                              &written, nullptr);
    CloseHandle(h);
    if (!ok || written != content.size()) {
      DeleteFileW(tmpPath.c_str());
      return false;
    }
  }

  if (!MoveFileExW(tmpPath.c_str(), widePath.c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(tmpPath.c_str());
    return false;
  }
  return true;
}

}  // namespace traynest
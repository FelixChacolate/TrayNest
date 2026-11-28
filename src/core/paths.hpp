#pragma once

#include <filesystem>
#include <string>

namespace traynest {

enum class ConfigLocationMode { Auto, Portable, AppData };

struct PathContext {
  std::filesystem::path exeDir;
  std::filesystem::path configDir;
  std::filesystem::path configFile;
  std::filesystem::path hiddenStateFile;
  std::filesystem::path logDir;
  bool portable = false;
};

PathContext ResolvePathContext(ConfigLocationMode mode = ConfigLocationMode::Auto);
bool AtomicWriteFileUtf8(const std::filesystem::path& target, std::string_view content);

// 实例命名空间:当 TRAYNEST_CONFIG_DIR(测试隔离)生效时,自动给 sink 窗口类名/
// 互斥体/命名管道追加 "Test" 后缀,避免 E2E 测试与用户生产中的守护互相
// 顶掉、误杀(FindWindow/--exit 只会命中同命名空间的实例)。
const std::wstring& InstanceNamespaceSuffix();
std::wstring SinkClassName();

}  // namespace traynest
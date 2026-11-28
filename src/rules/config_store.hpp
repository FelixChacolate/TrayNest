#pragma once

#include "rules/config_model.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace traynest {

struct ConfigLoadResult {
  TrayNestConfig config;
  bool usedBackup = false;
  std::string message;
};

class ConfigStore {
 public:
  ConfigStore() = default;
  explicit ConfigStore(std::filesystem::path configPath);

  ConfigLoadResult Load();
  bool Save(const TrayNestConfig& config);

  static TrayNestConfig DefaultConfig();
  static std::optional<AppRule> ParseAhkPreset(const std::filesystem::path& scriptPath);

  // 启动/热重载时对规则做卫生检查:移除自我吞噬规则(收纳 TrayNest 自己的窗口)、
  // 同 id 重复规则、空匹配损坏规则等。返回是否有改动。
  // testTargetAvailable:同目录 TrayNestTestTarget.exe 是否存在(开发模式标记)。
  // dropTestResidue=true 仅用于进程启动时清历史测试污染;热重载时置 false,
  // 否则 M6 热重载测试刚写入的 probe 规则会被立刻吃掉。
  static bool SanitizeRuntimeRules(TrayNestConfig& cfg, bool testTargetAvailable,
                                   bool dropTestResidue);

  const std::filesystem::path& Path() const { return path_; }
  const std::filesystem::path& BackupPath() const { return backupPath_; }

  static bool ParseConfigJson(const std::string& text, TrayNestConfig& out);

 private:
  static std::string SerializeConfig(const TrayNestConfig& config);

  std::filesystem::path path_;
  std::filesystem::path backupPath_;
};

}  // namespace traynest
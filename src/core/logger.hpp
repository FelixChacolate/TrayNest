#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace traynest {

enum class LogLevel { Debug, Info, Warn, Error };

class Logger {
 public:
  static Logger& Instance();

  void SetLogDirectory(std::filesystem::path path);
  void SetMinLevel(LogLevel level);

  void Log(LogLevel level, std::string_view message);
  void Debug(std::string_view message) { Log(LogLevel::Debug, message); }
  void Info(std::string_view message) { Log(LogLevel::Info, message); }
  void Warn(std::string_view message) { Log(LogLevel::Warn, message); }
  void Error(std::string_view message) { Log(LogLevel::Error, message); }

  std::vector<std::string> RecentEntries() const;

 private:
  Logger() = default;
  void RotateIfNeeded();

  mutable std::mutex mutex_;
  std::filesystem::path logDir_;
  LogLevel minLevel_ = LogLevel::Info;
  std::vector<std::string> ring_;
  static constexpr std::size_t kRingCap = 256;
};

}  // namespace traynest
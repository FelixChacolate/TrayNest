#include "core/logger.hpp"

#include "core/paths.hpp"
#include "core/strings.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace traynest {
namespace {

const char* LevelTag(LogLevel level) {
  switch (level) {
    case LogLevel::Debug:
      return "DEBUG";
    case LogLevel::Info:
      return "INFO";
    case LogLevel::Warn:
      return "WARN";
    case LogLevel::Error:
      return "ERROR";
  }
  return "?";
}

std::string FormatLine(LogLevel level, std::string_view message) {
  using Clock = std::chrono::system_clock;
  const auto now = Clock::now();
  const auto t = Clock::to_time_t(now);
  std::tm tm{};
  localtime_s(&tm, &t);

  std::ostringstream oss;
  oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S") << " [" << LevelTag(level)
      << "] " << message;
  return oss.str();
}

}  // namespace

Logger& Logger::Instance() {
  static Logger inst;
  return inst;
}

void Logger::SetLogDirectory(std::filesystem::path path) {
  std::lock_guard lock(mutex_);
  logDir_ = std::move(path);
  std::error_code ec;
  std::filesystem::create_directories(logDir_, ec);
}

void Logger::SetMinLevel(LogLevel level) {
  std::lock_guard lock(mutex_);
  minLevel_ = level;
}

void Logger::Log(LogLevel level, std::string_view message) {
  if (static_cast<int>(level) < static_cast<int>(minLevel_)) {
    return;
  }

  const std::string line = FormatLine(level, message);
  {
    std::lock_guard lock(mutex_);
    ring_.push_back(line);
    if (ring_.size() > kRingCap) {
      ring_.erase(ring_.begin());
    }
  }

  if (logDir_.empty()) {
    return;
  }

  std::lock_guard lock(mutex_);
  RotateIfNeeded();

  const std::filesystem::path file = std::filesystem::path(logDir_) / "traynest.log";
  std::ofstream out(file, std::ios::app | std::ios::binary);
  if (out) {
    out << line << '\n';
  }
}

std::vector<std::string> Logger::RecentEntries() const {
  std::lock_guard lock(mutex_);
  return ring_;
}

void Logger::RotateIfNeeded() {
  if (logDir_.empty()) {
    return;
  }
  const auto mainLog = std::filesystem::path(logDir_) / "traynest.log";
  std::error_code ec;
  if (!std::filesystem::exists(mainLog, ec)) {
    return;
  }
  constexpr std::uintmax_t kMaxBytes = 2ull * 1024 * 1024;
  const auto size = std::filesystem::file_size(mainLog, ec);
  if (ec || size < kMaxBytes) {
    return;
  }

  const auto bak2 = std::filesystem::path(logDir_) / "traynest.log.2";
  const auto bak1 = std::filesystem::path(logDir_) / "traynest.log.1";
  std::filesystem::remove(bak2, ec);
  if (std::filesystem::exists(bak1, ec)) {
    std::filesystem::rename(bak1, bak2, ec);
  }
  std::filesystem::rename(mainLog, bak1, ec);
}

}  // namespace traynest
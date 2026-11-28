#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace traynest {

struct HiddenWindowRecord {
  std::uint64_t hwnd = 0;
  std::uint32_t pid = 0;
  std::int64_t processCreateTimeUtc = 0;
  std::string exePath;
  std::string ruleId;
  std::string title;
  bool wasMaximized = false;
  bool mutedByTrayNest = false;
  std::vector<std::uint64_t> ownedHwnds;
};

struct HiddenStateDocument {
  int version = 1;
  std::uint32_t daemonPid = 0;
  std::string updatedAtUtc;
  std::vector<HiddenWindowRecord> hiddenWindows;
};

class HiddenStateStore {
 public:
  HiddenStateStore() = default;
  explicit HiddenStateStore(std::filesystem::path path);

  std::optional<HiddenStateDocument> Load();
  bool Save(const HiddenStateDocument& doc);

  static bool ValidateProcessIdentity(const HiddenWindowRecord& record,
                                      std::uint32_t pid, std::int64_t createTimeUtc);

 private:
  static bool ParseDocument(const std::string& text, HiddenStateDocument& out);
  static std::string SerializeDocument(const HiddenStateDocument& doc);

  std::filesystem::path path_;
};

}  // namespace traynest
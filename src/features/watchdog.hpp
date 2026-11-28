#pragma once

#include "rules/config_model.hpp"

#include <cstdint>
#include <string_view>
#include <functional>
#include <map>
#include <string>

namespace traynest {

class RuleMatcher;

enum class WatchdogDecision { Wait, Relaunch, TrippedPause };

class WatchdogPolicy {
 public:
  explicit WatchdogPolicy(int maxFailuresInWindow = 5, std::uint64_t windowMs = 60000,
                          std::uint64_t baseDelayMs = 1500);

  void OnProcessExit(std::uint32_t pid, std::uint64_t nowMs, bool intentionalExit);
  void OnRelaunchSuccess(std::uint32_t pid);
  WatchdogDecision NextAction(std::uint64_t nowMs, std::uint32_t pid,
                              bool processAlive) const;

  bool IsTripped() const { return tripped_; }

 private:
  int maxFailures_;
  std::uint64_t windowMs_;
  std::uint64_t baseDelayMs_;
  std::uint64_t windowStartMs_ = 0;
  int failures_ = 0;
  bool tripped_ = false;
  std::uint64_t lastExitMs_ = 0;
};

using WatchdogRelaunchHandler =
    std::function<bool(const AppRule& rule, const std::wstring& imagePath, std::uint32_t* newPid)>;

class WatchdogRuntime {
 public:
  void SetRelaunchHandler(WatchdogRelaunchHandler handler);
  void TrackForegroundTargets(const RuleMatcher& matcher);
  void MarkIntentionalStop(std::string_view ruleId);
  void Tick(std::uint64_t nowMs);

 private:
  struct Watched {
    AppRule rule;
    std::wstring imagePath;
    std::uint32_t pid = 0;
    std::uint64_t exitMs = 0;
    bool pendingRelaunch = false;
    bool intentionalStop = false;
  };

  bool ProcessAlive(std::uint32_t pid) const;

  WatchdogPolicy policy_;
  WatchdogRelaunchHandler relaunch_;
  std::map<std::string, Watched> watched_;
};

}  // namespace traynest
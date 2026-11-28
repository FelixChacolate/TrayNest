#include "features/watchdog.hpp"

#include "rules/rule_matcher.hpp"
#include "win32/window_classifier.hpp"

#include <Windows.h>

#include <algorithm>
#include <filesystem>

namespace traynest {

WatchdogPolicy::WatchdogPolicy(int maxFailuresInWindow, std::uint64_t windowMs,
                               std::uint64_t baseDelayMs)
    : maxFailures_(maxFailuresInWindow), windowMs_(windowMs), baseDelayMs_(baseDelayMs) {}

void WatchdogPolicy::OnProcessExit(std::uint32_t pid, std::uint64_t nowMs, bool intentionalExit) {
  (void)pid;
  lastExitMs_ = nowMs;
  if (intentionalExit) {
    failures_ = 0;
    tripped_ = false;
    return;
  }
  if (windowStartMs_ == 0 || nowMs > windowStartMs_ + windowMs_) {
    windowStartMs_ = nowMs;
    failures_ = 0;
  }
  ++failures_;
  if (failures_ >= maxFailures_) {
    tripped_ = true;
  }
}

void WatchdogPolicy::OnRelaunchSuccess(std::uint32_t pid) {
  (void)pid;
  failures_ = 0;
  tripped_ = false;
}

WatchdogDecision WatchdogPolicy::NextAction(std::uint64_t nowMs, std::uint32_t pid,
                                            bool processAlive) const {
  (void)pid;
  if (processAlive) {
    return WatchdogDecision::Wait;
  }
  if (tripped_) {
    return WatchdogDecision::TrippedPause;
  }
  if (lastExitMs_ > 0 && nowMs >= lastExitMs_ + baseDelayMs_) {
    return WatchdogDecision::Relaunch;
  }
  return WatchdogDecision::Wait;
}

void WatchdogRuntime::SetRelaunchHandler(WatchdogRelaunchHandler handler) {
  relaunch_ = std::move(handler);
}

bool WatchdogRuntime::ProcessAlive(std::uint32_t pid) const {
  if (pid == 0) {
    return false;
  }
  HANDLE proc = OpenProcess(SYNCHRONIZE, FALSE, pid);
  if (!proc) {
    return false;
  }
  const DWORD w = WaitForSingleObject(proc, 0);
  CloseHandle(proc);
  return w == WAIT_TIMEOUT;
}

void WatchdogRuntime::TrackForegroundTargets(const RuleMatcher& matcher) {
  struct Ctx {
    WatchdogRuntime* self;
    const RuleMatcher* matcher;
  } ctx{this, &matcher};

  EnumWindows(
      [](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        WatchdogRuntime* self = c->self;
        const RuleMatcher& matchRef = *c->matcher;

        WindowClassifier clf;
        if (clf.Classify(hwnd) != WindowKind::NormalApp) {
          return TRUE;
        }

        WindowFacts facts;
        wchar_t cls[256]{};
        wchar_t title[512]{};
        GetClassNameW(hwnd, cls, 256);
        GetWindowTextW(hwnd, title, 512);
        facts.windowClass = cls;
        facts.title = title;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == 0) {
          return TRUE;
        }
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!proc) {
          return TRUE;
        }
        wchar_t path[MAX_PATH]{};
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(proc, 0, path, &size)) {
          facts.exeFullPath = path;
          facts.exeName = std::filesystem::path(path).filename().wstring();
        }
        CloseHandle(proc);

        const auto match = matchRef.Match(facts);
        if (!match || !match->rule->behavior.watchdogRelaunch) {
          return TRUE;
        }

        Watched& w = self->watched_[match->rule->id];
        if (w.rule.id.empty()) {
          w.rule = *match->rule;
        }
        w.pid = pid;
        w.imagePath = facts.exeFullPath;
        w.intentionalStop = false;
        if (!w.pendingRelaunch) {
          w.exitMs = 0;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&ctx));
}

void WatchdogRuntime::MarkIntentionalStop(std::string_view ruleId) {
  const auto it = watched_.find(std::string(ruleId));
  if (it != watched_.end()) {
    it->second.intentionalStop = true;
    it->second.pendingRelaunch = false;
    policy_.OnProcessExit(it->second.pid, GetTickCount64(), true);
  }
}

void WatchdogRuntime::Tick(std::uint64_t nowMs) {
  for (auto& [ruleId, w] : watched_) {
    if (w.intentionalStop) {
      continue;
    }
  (void)ruleId;
    if (w.pid != 0 && ProcessAlive(w.pid)) {
      w.pendingRelaunch = false;
      w.exitMs = 0;
      continue;
    }

    if (w.pid != 0 && !ProcessAlive(w.pid)) {
      policy_.OnProcessExit(w.pid, nowMs, false);
      w.exitMs = nowMs;
      w.pid = 0;
      w.pendingRelaunch = true;
    }

    if (!w.pendingRelaunch || w.rule.id.empty()) {
      continue;
    }
    if (policy_.IsTripped()) {
      continue;
    }
    const int delay = std::max(200, w.rule.behavior.watchdogDelayMs);
    if (w.exitMs == 0 || nowMs < w.exitMs + static_cast<std::uint64_t>(delay)) {
      continue;
    }
    if (!relaunch_) {
      continue;
    }
    std::uint32_t newPid = 0;
    if (relaunch_(w.rule, w.imagePath, &newPid) && newPid != 0) {
      w.pid = newPid;
      w.pendingRelaunch = false;
      w.exitMs = 0;
      policy_.OnRelaunchSuccess(newPid);
    }
  }
}

}  // namespace traynest
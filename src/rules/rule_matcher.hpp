#pragma once

#include "rules/config_model.hpp"

#include <optional>
#include <string_view>

namespace traynest {

struct WindowFacts {
  std::wstring exeName;
  std::wstring exeFullPath;
  std::wstring windowClass;
  std::wstring title;
};

struct MatchResult {
  const AppRule* rule = nullptr;
  int score = -1;
};

class RuleMatcher {
 public:
  explicit RuleMatcher(TrayNestConfig cfg);

  std::optional<MatchResult> Match(const WindowFacts& facts) const;
  std::optional<MatchResult> MatchByRuleId(std::string_view ruleId) const;

 private:
  bool RuleMatches(const AppRule& rule, const WindowFacts& facts, int ruleIndex,
                   int& outScore) const;
  static int ComputeSpecificityScore(const AppRule& rule, int ruleIndex);

  TrayNestConfig config_;
};

}  // namespace traynest
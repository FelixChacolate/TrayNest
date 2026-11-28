#include "rules/rule_matcher.hpp"

#include "core/strings.hpp"

namespace traynest {
namespace {

std::wstring LowerWide(std::wstring s) {
  for (wchar_t& c : s) {
    if (c >= L'A' && c <= L'Z') {
      c = static_cast<wchar_t>(c - L'A' + L'a');
    }
  }
  return s;
}

bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) {
  return LowerWide(std::wstring(a)) == LowerWide(std::wstring(b));
}

bool PatternMatchOrStar(std::wstring_view text, std::string_view patternUtf8) {
  if (patternUtf8.empty() || patternUtf8 == "*") {
    return true;
  }
  return WildcardMatchCaseInsensitive(text, Utf8ToWide(patternUtf8));
}

}  // namespace

RuleMatcher::RuleMatcher(TrayNestConfig cfg) : config_(std::move(cfg)) {}

int RuleMatcher::ComputeSpecificityScore(const AppRule& rule, int ruleIndex) {
  int score = 0;
  if (rule.match.matchByFullPath && !rule.match.exeFullPath.empty()) {
    score += 4;
  }
  if (!rule.match.windowClass.empty() && rule.match.windowClass != "*") {
    score += 2;
  }
  if (!rule.match.titlePattern.empty() && rule.match.titlePattern != "*") {
    score += 1;
  }
  // earlier rules in array are preferred at equal score (lower index wins)
  score = score * 1000 + (1000 - ruleIndex);
  return score;
}

bool RuleMatcher::RuleMatches(const AppRule& rule, const WindowFacts& facts,
                              int ruleIndex, int& outScore) const {
  if (!rule.enabled) {
    return false;
  }

  if (!rule.match.exeName.empty()) {
    if (!EqualsIgnoreCase(facts.exeName, Utf8ToWide(rule.match.exeName))) {
      return false;
    }
  }

  if (rule.match.matchByFullPath && !rule.match.exeFullPath.empty()) {
    const auto want = LowerWide(Utf8ToWide(rule.match.exeFullPath));
    const auto have = LowerWide(facts.exeFullPath);
    if (want != have) {
      return false;
    }
  }

  if (!rule.match.excludeTitlePattern.empty() &&
      WildcardMatchCaseInsensitive(facts.title,
                                   Utf8ToWide(rule.match.excludeTitlePattern))) {
    return false;
  }

  if (!rule.match.windowClass.empty() && rule.match.windowClass != "*") {
    if (!PatternMatchOrStar(facts.windowClass, rule.match.windowClass)) {
      return false;
    }
  }

  if (!PatternMatchOrStar(facts.title, rule.match.titlePattern)) {
    return false;
  }

  outScore = ComputeSpecificityScore(rule, ruleIndex);
  return true;
}

std::optional<MatchResult> RuleMatcher::Match(const WindowFacts& facts) const {
  std::optional<MatchResult> best;
  for (int i = 0; i < static_cast<int>(config_.rules.size()); ++i) {
    const auto& rule = config_.rules[static_cast<std::size_t>(i)];
    int score = -1;
    if (!RuleMatches(rule, facts, i, score)) {
      continue;
    }
    if (!best || score > best->score) {
      best = MatchResult{&rule, score};
    }
  }
  return best;
}

std::optional<MatchResult> RuleMatcher::MatchByRuleId(std::string_view ruleId) const {
  for (const auto& rule : config_.rules) {
    if (rule.enabled && rule.id == ruleId) {
      return MatchResult{&rule, 0};
    }
  }
  return std::nullopt;
}

}  // namespace traynest
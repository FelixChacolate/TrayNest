#include "test_macros.hpp"

#include "rules/config_model.hpp"
#include "rules/rule_matcher.hpp"

#include <functional>
#include <stdexcept>
#include <vector>

static traynest::AppRule MakeRule(const char* id, bool fullPath, const char* cls,
                            const char* titlePattern, const char* exclude = nullptr) {
  traynest::AppRule r;
  r.id = id;
  r.enabled = true;
  r.match.exeName = "reaper.exe";
  r.match.matchByFullPath = fullPath;
  if (fullPath) {
    r.match.exeFullPath = "C:\\Program Files\\REAPER (x64)\\reaper.exe";
  }
  r.match.windowClass = cls ? cls : "*";
  r.match.titlePattern = titlePattern ? titlePattern : "*";
  if (exclude) {
    r.match.excludeTitlePattern = exclude;
  }
  return r;
}

void RegisterRuleMatcherTests() { (void)TestRegistry(); }

TRAYNEST_TEST(RuleMatcherSpecificityOrdering) {
  traynest::TrayNestConfig cfg;
  cfg.rules.push_back(MakeRule("generic", false, "*", "*"));
  cfg.rules.push_back(MakeRule("class-hit", false, "REAPERwnd", "*"));
  cfg.rules.push_back(MakeRule("path-hit", true, "REAPERwnd", "*Main*"));

  traynest::RuleMatcher matcher(cfg);
  traynest::WindowFacts facts;
  facts.exeName = L"reaper.exe";
  facts.exeFullPath = L"C:\\Program Files\\REAPER (x64)\\reaper.exe";
  facts.windowClass = L"REAPERwnd";
  facts.title = L"Example Project - REAPER";

  const auto hit = matcher.Match(facts);
  TRAYNEST_ASSERT(hit);
  TRAYNEST_ASSERT(hit->rule->id == "path-hit");
}

TRAYNEST_TEST(RuleMatcherExcludeSplashTitle) {
  traynest::TrayNestConfig cfg;
  cfg.rules.push_back(MakeRule("reaper", false, "REAPERwnd", "*", "*Splash*"));

  traynest::RuleMatcher matcher(cfg);
  traynest::WindowFacts splash;
  splash.exeName = L"reaper.exe";
  splash.exeFullPath = L"C:\\x\\reaper.exe";
  splash.windowClass = L"REAPERwnd";
  splash.title = L"REAPER Splash";
  TRAYNEST_ASSERT(!matcher.Match(splash));

  traynest::WindowFacts main;
  main = splash;
  main.title = L"Example Main";
  TRAYNEST_ASSERT(matcher.Match(main));
}
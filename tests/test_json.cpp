#include "test_macros.hpp"

#include "core/json.hpp"
#include "core/strings.hpp"

#include <cstdio>
#include <functional>
#include <stdexcept>
#include <vector>

void RegisterJsonTests() {}

TRAYNEST_TEST(JsonRoundTripChinesePath) {
  traynest::json::Object root;
  root["path"] = traynest::json::Value("D:/音乐/测试/配置.json");
  root["title"] = traynest::json::Value("窗口标题");
  traynest::json::Value v(std::move(root));
  const std::string text = traynest::json::Serialize(v, true);
  const traynest::json::Value back = traynest::json::Parse(text);
  TRAYNEST_ASSERT(back.AsObject().at("path").AsString().find("音乐") != std::string::npos);
  const std::string again = traynest::json::Serialize(back, false);
  const traynest::json::Value back2 = traynest::json::Parse(again);
  TRAYNEST_ASSERT(back2.AsObject().at("title").AsString() == "窗口标题");
}

TRAYNEST_TEST(JsonMalformedDoesNotCrash) {
  bool threw = false;
  try {
    (void)traynest::json::Parse("{invalid");
  } catch (const traynest::json::ParseError&) {
    threw = true;
  }
  TRAYNEST_ASSERT(threw);
  try {
    (void)traynest::json::Parse("{\"a\":1,}");
    threw = false;
  } catch (const traynest::json::ParseError&) {
    threw = true;
  }
  TRAYNEST_ASSERT(threw);
}

TRAYNEST_TEST(JsonUnicodeEscapeSurrogatePair) {
  const traynest::json::Value v = traynest::json::Parse("[\"\\uD83D\\uDE00\"]");
  TRAYNEST_ASSERT(v.AsArray().size() == 1);
  const std::string& s = v.AsArray()[0].AsString();
  TRAYNEST_ASSERT(!s.empty());
}

TRAYNEST_TEST(WildcardMatchCaseInsensitive) {
  TRAYNEST_ASSERT(traynest::WildcardMatchCaseInsensitive(L"Hello.EXE", L"*.exe"));
  TRAYNEST_ASSERT(traynest::WildcardMatchCaseInsensitive(L"foo_bar", L"FOO*"));
  TRAYNEST_ASSERT(!traynest::WildcardMatchCaseInsensitive(L"abc", L"*.zzz"));
  TRAYNEST_ASSERT(traynest::WildcardMatchCaseInsensitiveUtf8("Reaper.exe", "reaper.exe"));
  TRAYNEST_ASSERT(traynest::WildcardMatchCaseInsensitiveUtf8("mix_CASE", "MiX*"));
}
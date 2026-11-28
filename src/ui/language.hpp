#pragma once

#include <array>
#include <string_view>
#include <windows.h>

namespace traynest::ui {

struct Language {
  const char* code;
  const wchar_t* label;
};

inline constexpr std::array kLanguages {
    Language{"auto", L""}, Language{"zh-CN", L"简体中文"}, Language{"en", L"English"},
    Language{"zh-TW", L"繁體中文"}, Language{"ja", L"日本語"}, Language{"ko", L"한국어"},
    Language{"fr", L"Français"}, Language{"de", L"Deutsch"}, Language{"es", L"Español"},
    Language{"pt", L"Português"}, Language{"ru", L"Русский"},
};

std::size_t ResolveLanguage(std::string_view choice, LANGID systemLanguage);
void SetLanguage(std::string_view choice);
const wchar_t* TextLocale();
const wchar_t* Tr(const wchar_t* chinese, const wchar_t* english);

}  // namespace traynest::ui

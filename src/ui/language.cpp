#include "ui/language.hpp"

#include <map>

namespace traynest::ui {
namespace {

std::size_t activeLanguage = 2;
using Translations = std::array<const wchar_t*, kLanguages.size() - 3>;
const std::map<std::wstring_view, Translations> kTranslations {
#include "ui/translations.inc"
};

}  // namespace

std::size_t ResolveLanguage(std::string_view choice, LANGID systemLanguage) {
  if (choice == "en-US") {
    return 2;
  }
  for (std::size_t i = 1; i < kLanguages.size(); ++i) {
    if (choice == kLanguages[i].code) {
      return i;
    }
  }
  switch (PRIMARYLANGID(systemLanguage)) {
    case LANG_CHINESE:
      switch (SUBLANGID(systemLanguage)) {
        case SUBLANG_CHINESE_TRADITIONAL:
        case SUBLANG_CHINESE_HONGKONG:
        case SUBLANG_CHINESE_MACAU:
          return 3;
        default:
          return 1;
      }
    case LANG_JAPANESE: return 4;
    case LANG_KOREAN: return 5;
    case LANG_FRENCH: return 6;
    case LANG_GERMAN: return 7;
    case LANG_SPANISH: return 8;
    case LANG_PORTUGUESE: return 9;
    case LANG_RUSSIAN: return 10;
    default: return 2;
  }
}

void SetLanguage(std::string_view choice) {
  activeLanguage = ResolveLanguage(choice, GetUserDefaultUILanguage());
}

const wchar_t* TextLocale() {
  constexpr std::array locales{L"en-US", L"zh-CN", L"en-US", L"zh-TW", L"ja-JP",
                              L"ko-KR", L"fr-FR", L"de-DE", L"es-ES", L"pt-BR", L"ru-RU"};
  static_assert(locales.size() == kLanguages.size());
  return locales[activeLanguage];
}

const wchar_t* Tr(const wchar_t* chinese, const wchar_t* english) {
  if (activeLanguage == 1) {
    return chinese;
  }
  if (activeLanguage == 2) {
    return english;
  }
  const auto found = kTranslations.find(chinese);
  if (found == kTranslations.end()) {
    return english;
  }
  const auto value = found->second[activeLanguage - 3];
  return value != nullptr ? value : english;
}

}  // namespace traynest::ui

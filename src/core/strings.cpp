#include "core/strings.hpp"

#include <windows.h>

#include <vector>

namespace traynest {
namespace {

bool WildcardMatchImpl(std::wstring_view text, std::wstring_view pattern) {
  std::size_t ti = 0;
  std::size_t pi = 0;
  std::size_t starPi = std::wstring_view::npos;
  std::size_t starTi = 0;

  auto lower = [](wchar_t c) {
    if (c >= L'A' && c <= L'Z') {
      return static_cast<wchar_t>(c - L'A' + L'a');
    }
    return c;
  };

  while (ti < text.size()) {
    if (pi < pattern.size()) {
      const wchar_t pc = lower(pattern[pi]);
      const wchar_t tc = lower(text[ti]);
      if (pc == L'?' || pc == tc) {
        ++ti;
        ++pi;
        continue;
      }
      if (pc == L'*') {
        starPi = pi++;
        starTi = ti;
        continue;
      }
    }
    if (starPi != std::wstring_view::npos) {
      ti = ++starTi;
      pi = starPi + 1;
      continue;
    }
    return false;
  }

  while (pi < pattern.size() && pattern[pi] == L'*') {
    ++pi;
  }
  return pi == pattern.size();
}

}  // namespace

std::wstring Utf8ToWide(std::string_view utf8) {
  if (utf8.empty()) {
    return {};
  }
  const int needed =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                          static_cast<int>(utf8.size()), nullptr, 0);
  if (needed <= 0) {
    return {};
  }
  std::wstring wide(static_cast<std::size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                      static_cast<int>(utf8.size()), wide.data(), needed);
  return wide;
}

std::string WideToUtf8(std::wstring_view wide) {
  if (wide.empty()) {
    return {};
  }
  const int needed = WideCharToMultiByte(
      CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()),
      nullptr, 0, nullptr, nullptr);
  if (needed <= 0) {
    return {};
  }
  std::string utf8(static_cast<std::size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(),
                      static_cast<int>(wide.size()), utf8.data(), needed, nullptr,
                      nullptr);
  return utf8;
}

std::string ToLowerAscii(std::string_view s) {
  std::string out(s);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return out;
}

bool WildcardMatchCaseInsensitive(std::wstring_view text,
                                  std::wstring_view pattern) {
  return WildcardMatchImpl(text, pattern);
}

bool WildcardMatchCaseInsensitiveUtf8(std::string_view text,
                                      std::string_view pattern) {
  return WildcardMatchCaseInsensitive(Utf8ToWide(text), Utf8ToWide(pattern));
}

std::string PathBasename(std::string_view path) {
  const auto pos = path.find_last_of("/\\");
  if (pos == std::string_view::npos) {
    return std::string(path);
  }
  return std::string(path.substr(pos + 1));
}

}  // namespace traynest
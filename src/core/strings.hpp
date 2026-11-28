#pragma once

#include <string>
#include <string_view>

namespace traynest {

std::wstring Utf8ToWide(std::string_view utf8);
std::string WideToUtf8(std::wstring_view wide);
std::string ToLowerAscii(std::string_view s);

bool WildcardMatchCaseInsensitive(std::wstring_view text, std::wstring_view pattern);
bool WildcardMatchCaseInsensitiveUtf8(std::string_view text, std::string_view pattern);

std::string PathBasename(std::string_view path);

}  // namespace traynest
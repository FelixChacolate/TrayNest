#pragma once

#include "core/raii.hpp"

#include <windows.h>

namespace traynest {

class IconExtractor {
 public:
  static UniqueIcon ExtractWindowIcon(HWND hwnd);
};

}  // namespace traynest
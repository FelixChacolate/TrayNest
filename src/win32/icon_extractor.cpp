#include "win32/icon_extractor.hpp"

namespace traynest {

UniqueIcon IconExtractor::ExtractWindowIcon(HWND hwnd) {
  if (hwnd == nullptr) {
    return {};
  }
  HICON icon = reinterpret_cast<HICON>(SendMessageW(hwnd, WM_GETICON, ICON_BIG, 0));
  if (icon == nullptr) {
    icon = reinterpret_cast<HICON>(SendMessageW(hwnd, WM_GETICON, ICON_SMALL, 0));
  }
  if (icon == nullptr) {
    icon = reinterpret_cast<HICON>(
        GetClassLongPtrW(hwnd, GCLP_HICONSM));
  }
  if (icon == nullptr) {
    icon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICON));
  }
  if (icon == nullptr) {
    return {};
  }
  return MakeUniqueIcon(CopyIcon(icon));
}

}  // namespace traynest
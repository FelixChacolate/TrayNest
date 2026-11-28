#include "win32/virtual_desktop.hpp"

#include "core/strings.hpp"

#include <ShObjIdl.h>

namespace traynest {
namespace {

struct DesktopManager {
  IVirtualDesktopManager* ptr = nullptr;
  DesktopManager() {
    CoCreateInstance(__uuidof(VirtualDesktopManager), nullptr, CLSCTX_ALL,
                     __uuidof(IVirtualDesktopManager), reinterpret_cast<void**>(&ptr));
  }
  ~DesktopManager() {
    if (ptr != nullptr) {
      ptr->Release();
    }
  }
};

bool OnCurrentDesktop(HWND hwnd) {
  DesktopManager mgr;
  if (mgr.ptr == nullptr) {
    return true;
  }
  INT onCurrent = FALSE;
  if (FAILED(mgr.ptr->IsWindowOnCurrentVirtualDesktop(hwnd, &onCurrent))) {
    return true;
  }
  return onCurrent != FALSE;
}

}  // namespace

bool ShouldManageWindowOnDesktop(HWND hwnd, const std::string& virtualDesktopMode) {
  if (hwnd == nullptr || !IsWindow(hwnd)) {
    return false;
  }
  if (ToLowerAscii(virtualDesktopMode) == "alldesktops") {
    return true;
  }
  return OnCurrentDesktop(hwnd);
}

}  // namespace traynest
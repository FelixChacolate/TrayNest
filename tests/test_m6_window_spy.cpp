#include "test_macros.hpp"

#include <windows.h>

#include <functional>
#include <stdexcept>
#include <vector>

#include "ui/window_spy.hpp"

void RegisterM6WindowSpyTests() { (void)TestRegistry(); }

TRAYNEST_TEST(M6WindowSpyOverlayOpens) {
  traynest::ui::WindowSpy spy;
  spy.BeginPick(nullptr, [](HWND) {});
  for (int i = 0; i < 20; ++i) {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE) > 0) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (spy.IsActive()) {
      break;
    }
    Sleep(50);
  }
  TRAYNEST_ASSERT(spy.IsActive());
  spy.Cancel();
  Sleep(50);
  TRAYNEST_ASSERT(!spy.IsActive());
}
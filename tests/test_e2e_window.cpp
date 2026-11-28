#include "test_macros.hpp"

#include "win32/icon_extractor.hpp"
#include "win32/window_classifier.hpp"
#include "win32/window_ops.hpp"

#include <functional>
#include <stdexcept>
#include <vector>

void RegisterE2eWindowTests() { (void)TestRegistry(); }

namespace {
const wchar_t kTestClass[] = L"TrayNestTestWindowClass";

LRESULT CALLBACK TestWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_DESTROY) {
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND CreateTestWindow() {
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kTestClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassW(&wc);
    registered = true;
  }
  return CreateWindowExW(0, kTestClass, L"TrayNest Test Target", WS_OVERLAPPEDWINDOW,
                         CW_USEDEFAULT, CW_USEDEFAULT, 480, 320, nullptr, nullptr,
                         GetModuleHandleW(nullptr), nullptr);
}
}  // namespace

TRAYNEST_TEST(WindowClassifierRejectsShellAndAcceptsTarget) {
  traynest::WindowClassifier clf;
  const HWND progman = FindWindowW(L"Progman", nullptr);
  if (progman != nullptr) {
    TRAYNEST_ASSERT(clf.Classify(progman) == traynest::WindowKind::SystemShell);
  }
  const HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
  if (tray != nullptr) {
    TRAYNEST_ASSERT(clf.Classify(tray) == traynest::WindowKind::SystemShell);
  }

  const HWND test = CreateTestWindow();
  ShowWindow(test, SW_SHOW);
  TRAYNEST_ASSERT(clf.IsManageable(test));
  DestroyWindow(test);
}

TRAYNEST_TEST(WindowOpsPreservesMaximizedAcrossHideShow) {
  const HWND test = CreateTestWindow();
  ShowWindow(test, SW_SHOWMAXIMIZED);
  const auto snap = traynest::WindowOps::CapturePlacement(test);
  TRAYNEST_ASSERT(snap.valid);
  TRAYNEST_ASSERT(traynest::WindowOps::HideWindow(test));
  TRAYNEST_ASSERT(!IsWindowVisible(test));
  TRAYNEST_ASSERT(traynest::WindowOps::RestoreWindow(test, snap, false));
  TRAYNEST_ASSERT(IsZoomed(test) == TRUE);
  DestroyWindow(test);
}

TRAYNEST_TEST(IconExtractorReturnsCopy) {
  const HWND test = CreateTestWindow();
  ShowWindow(test, SW_SHOW);
  auto icon = traynest::IconExtractor::ExtractWindowIcon(test);
  TRAYNEST_ASSERT(static_cast<bool>(icon));
  DestroyWindow(test);
}
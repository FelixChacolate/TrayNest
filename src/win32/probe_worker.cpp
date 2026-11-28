#include "win32/probe_worker.hpp"

#include "core/raii.hpp"

#include <windows.h>
#include <oleauto.h>
#include <UIAutomation.h>

#include <algorithm>
#include <string>

namespace traynest {
namespace {

std::uint64_t NowMs() { return GetTickCount64(); }

bool TryUiaButtonRect(HWND hwnd, bool wantClose, RECT* out) {
  if (out == nullptr) {
    return false;
  }
  ComPtr<IUIAutomation2> automation;
  if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                             IID_PPV_ARGS(automation.GetAddressOf())))) {
    return false;
  }
  automation->put_ConnectionTimeout(100);
  automation->put_TransactionTimeout(100);
  ComPtr<IUIAutomationElement> root;
  if (FAILED(automation->ElementFromHandle(hwnd, root.GetAddressOf()))) {
    return false;
  }
  ComPtr<IUIAutomationCondition> typeCond;
  VARIANT varType{};
  varType.vt = VT_I4;
  varType.lVal = UIA_ButtonControlTypeId;
  if (FAILED(automation->CreatePropertyCondition(UIA_ControlTypePropertyId, varType, typeCond.GetAddressOf()))) {
    return false;
  }
  ComPtr<IUIAutomationElementArray> buttons;
  if (FAILED(root->FindAll(TreeScope_Children, typeCond.Get(), buttons.GetAddressOf()))) {
    return false;
  }
  int count = 0;
  buttons->get_Length(&count);
  bool found = false;
  for (int i = 0; i < count; ++i) {
    ComPtr<IUIAutomationElement> btn;
    if (FAILED(buttons->GetElement(i, btn.GetAddressOf())) || !btn) {
      continue;
    }
    BSTR name = nullptr;
    btn->get_CurrentName(&name);
    std::wstring wname = name != nullptr ? std::wstring(name) : std::wstring();
    if (name != nullptr) {
      SysFreeString(name);
    }
    if (wname.empty()) {
      continue;
    }
    const bool closeName = (wname == L"Close" || wname == L"关闭");
    const bool minName = (wname == L"Minimize" || wname == L"最小化");
    if ((wantClose && !closeName) || (!wantClose && !minName)) {
      continue;
    }
    RECT rc{};
    if (SUCCEEDED(btn->get_CurrentBoundingRectangle(&rc))) {
      *out = rc;
      found = true;
      break;
    }
  }
  return found;
}

bool ValidCaptionButton(const RECT& rect, const RECT& window) {
  return !IsRectEmpty(&rect) && rect.left >= window.left && rect.right <= window.right &&
         rect.top >= window.top && rect.bottom <= window.top + (window.bottom - window.top) / 3;
}

}  // namespace

ProbeWorker::ProbeWorker() = default;

ProbeWorker::~ProbeWorker() { Stop(); }

void ProbeWorker::Start() {
  if (running_.exchange(true)) {
    return;
  }
  thread_ = std::thread([this] { ThreadMain(); });
}

void ProbeWorker::Stop() {
  if (!running_.exchange(false)) {
    return;
  }
  if (thread_.joinable()) {
    thread_.join();
  }
}

void ProbeWorker::RequestProbe(HWND hwnd, POINT screenPt) {
  if (!hwnd || !running_.load()) {
    return;
  }
  std::unique_lock lock(pendingMutex_, std::try_to_lock);
  if (lock.owns_lock() && !hasPending_) {
    pendingHwnd_ = hwnd;
    pendingPt_ = screenPt;
    hasPending_ = true;
  }
}

bool ProbeWorker::TryReadCache(HWND hwnd, TitlebarCacheEntry* out) const {
  if (out == nullptr) {
    return false;
  }
  std::unique_lock lock(cacheMutex_, std::try_to_lock);
  if (!lock.owns_lock() || cache_.hwnd != hwnd || cache_.validUntilMs < NowMs()) {
    return false;
  }
  *out = cache_;
  return true;
}

void ProbeWorker::ThreadMain() {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  while (running_.load(std::memory_order_acquire)) {
    HWND hwnd = nullptr;
    POINT pt{};
    {
      std::lock_guard lock(pendingMutex_);
      if (hasPending_) {
        hwnd = pendingHwnd_;
        pt = pendingPt_;
        hasPending_ = false;
      }
    }
    if (hwnd == nullptr) {
      Sleep(5);
      continue;
    }
    ProcessProbe(hwnd, pt);
  }
  CoUninitialize();
}

void ProbeWorker::ProcessProbe(HWND hwnd, POINT screenPt) {
  if (!IsWindow(hwnd)) {
    return;
  }

  TitlebarCacheEntry entry;
  entry.hwnd = hwnd;
  GetWindowRect(hwnd, &entry.windowRect);
  entry.validUntilMs = NowMs() + 1500;

  TITLEBARINFOEX info{sizeof(info)};
  if (SendMessageTimeoutW(hwnd, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info),
                          SMTO_ABORTIFHUNG | SMTO_BLOCK, 35, nullptr)) {
    // TITLEBARINFOEX indexes follow the Win32 title-bar accessibility order.
    constexpr int kMinimize = 2;
    constexpr int kClose = 5;
    constexpr DWORD kUnavailable = STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE;
    entry.hasMin = !(info.rgstate[kMinimize] & kUnavailable) &&
                   ValidCaptionButton(info.rgrect[kMinimize], entry.windowRect);
    entry.hasClose = !(info.rgstate[kClose] & kUnavailable) &&
                     ValidCaptionButton(info.rgrect[kClose], entry.windowRect);
    entry.minRect = info.rgrect[kMinimize];
    entry.closeRect = info.rgrect[kClose];
  }
  // Custom captions may expose buttons through UI Automation without native title-bar metadata.
  if (!entry.hasClose && TryUiaButtonRect(hwnd, true, &entry.closeRect)) {
    entry.hasClose = ValidCaptionButton(entry.closeRect, entry.windowRect) &&
                     PtInRect(&entry.closeRect, screenPt);
  }
  if (!entry.hasMin && TryUiaButtonRect(hwnd, false, &entry.minRect)) {
    entry.hasMin = ValidCaptionButton(entry.minRect, entry.windowRect) &&
                   PtInRect(&entry.minRect, screenPt);
  }

  std::lock_guard lock(cacheMutex_);
  cache_ = entry;
}

}  // namespace traynest
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>

namespace traynest {

struct TitlebarCacheEntry {
  HWND hwnd = nullptr;
  RECT windowRect{};
  RECT closeRect{};
  RECT minRect{};
  std::uint64_t validUntilMs = 0;
  bool hasClose = false;
  bool hasMin = false;
};

class ProbeWorker {
 public:
  ProbeWorker();
  ~ProbeWorker();

  void Start();
  void Stop();

  void RequestProbe(HWND hwnd, POINT screenPt);
  bool TryReadCache(HWND hwnd, TitlebarCacheEntry* out) const;

 private:
  void ThreadMain();
  void ProcessProbe(HWND hwnd, POINT screenPt);

  mutable std::mutex cacheMutex_;
  TitlebarCacheEntry cache_{};
  std::atomic<bool> running_{false};
  std::thread thread_;
  std::mutex pendingMutex_;
  HWND pendingHwnd_ = nullptr;
  POINT pendingPt_{};
  bool hasPending_ = false;
};

}  // namespace traynest
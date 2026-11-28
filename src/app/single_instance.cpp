#include "app/single_instance.hpp"

#include "core/paths.hpp"

namespace traynest {

bool SingleInstanceLock::Acquire() {
  const std::wstring name = L"Local\\TrayNest_SingleInstance_v1" + InstanceNamespaceSuffix();
  HANDLE h = CreateMutexW(nullptr, TRUE, name.c_str());
  if (h == nullptr) {
    return false;
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    CloseHandle(h);
    return false;
  }
  mutex_ = MakeUniqueHandle(h);
  return true;
}

void SingleInstanceLock::Release() {
  if (mutex_) {
    ReleaseMutex(mutex_.get());
    mutex_.reset();
  }
}

}  // namespace traynest
#pragma once

#include <windows.h>

#include <memory>
#include <utility>

namespace traynest {

struct HandleCloser {
  void operator()(HANDLE h) const noexcept {
    if (h != nullptr && h != INVALID_HANDLE_VALUE) {
      CloseHandle(h);
    }
  }
};

using UniqueHandle = std::unique_ptr<void, HandleCloser>;

inline UniqueHandle MakeUniqueHandle(HANDLE h) {
  return UniqueHandle(h);
}

struct IconDeleter {
  void operator()(HICON h) const noexcept {
    if (h != nullptr) {
      DestroyIcon(h);
    }
  }
};

using UniqueIcon = std::unique_ptr<std::remove_pointer_t<HICON>, IconDeleter>;

inline UniqueIcon MakeUniqueIcon(HICON h) {
  return UniqueIcon(h);
}

struct MenuDeleter {
  void operator()(HMENU h) const noexcept {
    if (h != nullptr) {
      DestroyMenu(h);
    }
  }
};

using UniqueMenu = std::unique_ptr<std::remove_pointer_t<HMENU>, MenuDeleter>;

struct HdcDeleter {
  void operator()(HDC h) const noexcept {
    if (h != nullptr) {
      DeleteDC(h);
    }
  }
};

using UniqueHdc = std::unique_ptr<std::remove_pointer_t<HDC>, HdcDeleter>;

template <typename T>
class ComPtr {
 public:
  ComPtr() noexcept = default;
  explicit ComPtr(T* p) noexcept : ptr_(p) {}
  ComPtr(const ComPtr&) = delete;
  ComPtr& operator=(const ComPtr&) = delete;

  ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }
  ComPtr& operator=(ComPtr&& other) noexcept {
    if (this != &other) {
      Reset();
      ptr_ = other.ptr_;
      other.ptr_ = nullptr;
    }
    return *this;
  }

  ~ComPtr() { Reset(); }

  T* Get() const noexcept { return ptr_; }
  T** GetAddressOf() noexcept { return &ptr_; }
  T* operator->() const noexcept { return ptr_; }
  explicit operator bool() const noexcept { return ptr_ != nullptr; }

  void Reset(T* p = nullptr) noexcept {
    if (ptr_ != nullptr) {
      ptr_->Release();
    }
    ptr_ = p;
  }

  T* Detach() noexcept {
    T* p = ptr_;
    ptr_ = nullptr;
    return p;
  }

 private:
  T* ptr_ = nullptr;
};

}  // namespace traynest
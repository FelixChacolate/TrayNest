#pragma once

#include "core/raii.hpp"

namespace traynest {

class SingleInstanceLock {
 public:
  bool Acquire();
  void Release();

 private:
  UniqueHandle mutex_;
};

}  // namespace traynest
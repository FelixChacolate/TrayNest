#pragma once

#include <cstdint>

namespace traynest {

class AudioVolumeGuard {
 public:
  bool MuteProcess(std::uint32_t pid);
  bool RestoreProcess(std::uint32_t pid);
};

}  // namespace traynest
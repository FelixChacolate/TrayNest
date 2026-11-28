#include "features/audio_guard.hpp"

#include <audiopolicy.h>
#include <mmdeviceapi.h>

namespace traynest {
namespace {

bool SessionMatchesPid(IAudioSessionControl* ctrl, std::uint32_t pid) {
  if (ctrl == nullptr || pid == 0) {
    return false;
  }
  IAudioSessionControl2* ctrl2 = nullptr;
  if (FAILED(ctrl->QueryInterface(IID_PPV_ARGS(&ctrl2)))) {
    return false;
  }
  DWORD sessionPid = 0;
  const bool ok = SUCCEEDED(ctrl2->GetProcessId(&sessionPid));
  ctrl2->Release();
  return ok && sessionPid == pid;
}

bool ForEachSession(std::uint32_t pid, bool mute) {
  IMMDeviceEnumerator* enumerator = nullptr;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              IID_PPV_ARGS(&enumerator)))) {
    return false;
  }
  IMMDevice* device = nullptr;
  if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device))) {
    enumerator->Release();
    return false;
  }
  IAudioSessionManager2* manager = nullptr;
  if (FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(&manager)))) {
    device->Release();
    enumerator->Release();
    return false;
  }
  IAudioSessionEnumerator* sessionEnum = nullptr;
  if (FAILED(manager->GetSessionEnumerator(&sessionEnum))) {
    manager->Release();
    device->Release();
    enumerator->Release();
    return false;
  }
  int count = 0;
  bool changed = false;
  if (SUCCEEDED(sessionEnum->GetCount(&count))) {
    for (int i = 0; i < count; ++i) {
      IAudioSessionControl* ctrl = nullptr;
      if (FAILED(sessionEnum->GetSession(i, &ctrl)) || ctrl == nullptr) {
        continue;
      }
      if (!SessionMatchesPid(ctrl, pid)) {
        ctrl->Release();
        continue;
      }
      ISimpleAudioVolume* volume = nullptr;
      if (SUCCEEDED(ctrl->QueryInterface(IID_PPV_ARGS(&volume)))) {
        if (SUCCEEDED(volume->SetMasterVolume(mute ? 0.0f : 1.0f, nullptr))) {
          changed = true;
        }
        volume->Release();
      }
      ctrl->Release();
    }
  }
  sessionEnum->Release();
  manager->Release();
  device->Release();
  enumerator->Release();
  return changed;
}

}  // namespace

bool AudioVolumeGuard::MuteProcess(std::uint32_t pid) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  return ForEachSession(pid, true);
}

bool AudioVolumeGuard::RestoreProcess(std::uint32_t pid) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  return ForEachSession(pid, false);
}

}  // namespace traynest
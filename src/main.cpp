#include "app/daemon.hpp"

#include <shellapi.h>
#include <windows.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  traynest::TrayNestDaemon daemon;
  const int rc = daemon.Run(argc, argv);
  if (argv != nullptr) {
    LocalFree(argv);
  }
  return rc;
}
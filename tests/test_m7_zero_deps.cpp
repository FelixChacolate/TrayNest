#include "test_macros.hpp"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

void RegisterM7ZeroDepsTests() { (void)TestRegistry(); }

namespace {

std::string CaptureCommandOutput(const std::string& command) {
  FILE* pipe = _popen(command.c_str(), "rt");
  if (pipe == nullptr) {
    return {};
  }
  std::ostringstream out;
  char line[512];
  while (fgets(line, sizeof(line), pipe) != nullptr) {
    out << line;
  }
  _pclose(pipe);
  return out.str();
}

std::filesystem::path ResolveDumpBinExe() {
  namespace fs = std::filesystem;
  const fs::path vswhere =
      R"(C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe)";
  if (fs::is_regular_file(vswhere)) {
    const std::string cmd =
        "\"" + vswhere.string() +
        "\" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 "
        "-find VC\\Tools\\MSVC\\*\\bin\\Hostx64\\x64\\dumpbin.exe";
    const std::string text = CaptureCommandOutput(cmd);
    std::string best;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
      if (!line.empty() && line.back() == '\r') {
        line.pop_back();
      }
      if (!line.empty() && fs::is_regular_file(line)) {
        best = line;
      }
    }
    if (!best.empty()) {
      return fs::path(best);
    }
  }

  const fs::path roots[] = {
      R"(C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\MSVC)",
      R"(C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Tools\MSVC)",
      R"(C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Tools\MSVC)",
  };
  std::wstring bestVersion;
  fs::path bestExe;
  for (const auto& root : roots) {
    if (!fs::is_directory(root)) {
      continue;
    }
    for (const auto& entry : fs::directory_iterator(root)) {
      const auto cand = entry.path() / "bin" / "Hostx64" / "x64" / "dumpbin.exe";
      const auto ver = entry.path().filename().wstring();
      if (fs::is_regular_file(cand) && ver > bestVersion) {
        bestVersion = ver;
        bestExe = cand;
      }
    }
  }
  return bestExe;
}

}  // namespace

TRAYNEST_TEST(M7TrayNestExeHasNoVcRuntime) {
  const auto exe = std::filesystem::path(L"build") / L"TrayNest.exe";
  TRAYNEST_ASSERT(std::filesystem::exists(exe));
  std::ifstream in(exe, std::ios::binary);
  std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  TRAYNEST_ASSERT(bytes.find("VCRUNTIME140.dll") == std::string::npos);
  TRAYNEST_ASSERT(bytes.find("MSVCP140.dll") == std::string::npos);
}

TRAYNEST_TEST(M7DumpBinDependentsSystemOnly) {
  const auto dumpbin = ResolveDumpBinExe();
  TRAYNEST_ASSERT(!dumpbin.empty());
  const std::string cmd =
      "\"" + dumpbin.string() + "\" /dependents build\\TrayNest.exe";
  const std::string text = CaptureCommandOutput(cmd);
  TRAYNEST_ASSERT(!text.empty());
  TRAYNEST_ASSERT(text.find("VCRUNTIME") == std::string::npos);
  TRAYNEST_ASSERT(text.find("MSVCP") == std::string::npos);
  TRAYNEST_ASSERT(text.find("KERNEL32.dll") != std::string::npos);
  TRAYNEST_ASSERT(text.find("USER32.dll") != std::string::npos);
}
#include "rules/hidden_state.hpp"

#include "core/json.hpp"
#include "core/paths.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>

namespace traynest {
namespace {

std::string ReadAll(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return {};
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

std::uint64_t ParseHwndHex(const std::string& s) {
  std::string t = s;
  if (t.rfind("0x", 0) == 0) {
    t = t.substr(2);
  }
  return std::stoull(t, nullptr, 16);
}

}  // namespace

HiddenStateStore::HiddenStateStore(std::filesystem::path path) : path_(std::move(path)) {}

bool HiddenStateStore::ParseDocument(const std::string& text, HiddenStateDocument& out) {
  const json::Value root = json::Parse(text);
  const auto& obj = root.AsObject();
  out.version = static_cast<int>(obj.at("version").AsNumber());
  out.daemonPid = static_cast<std::uint32_t>(obj.at("daemonPid").AsNumber());
  out.updatedAtUtc = obj.at("updatedAtUtc").AsString();
  out.hiddenWindows.clear();
  for (const auto& hv : obj.at("hiddenWindows").AsArray()) {
    const auto& ho = hv.AsObject();
    HiddenWindowRecord rec;
    rec.hwnd = ParseHwndHex(ho.at("hwnd").AsString());
    rec.pid = static_cast<std::uint32_t>(ho.at("pid").AsNumber());
    if (const auto it = ho.find("processCreateTimeUtc"); it != ho.end()) {
      if (it->second.GetType() == json::Value::Type::String) {
        rec.processCreateTimeUtc = std::stoll(it->second.AsString());
      } else {
        rec.processCreateTimeUtc = static_cast<std::int64_t>(it->second.AsNumber());
      }
    }
    rec.exePath = ho.at("exePath").AsString();
    rec.ruleId = ho.at("ruleId").AsString();
    rec.title = ho.at("title").AsString();
    rec.wasMaximized = ho.at("wasMaximized").AsBool();
    rec.mutedByTrayNest = false;
    if (const auto it = ho.find("mutedByTrayNest"); it != ho.end()) {
      rec.mutedByTrayNest = it->second.AsBool();
    } else if (const auto legacy = ho.find("mutedByTrayGuard"); legacy != ho.end()) {
      rec.mutedByTrayNest = legacy->second.AsBool();
    }
    out.hiddenWindows.push_back(std::move(rec));
  }
  return true;
}

std::string HiddenStateStore::SerializeDocument(const HiddenStateDocument& doc) {
  json::Object root;
  root.emplace("version", json::Value(doc.version));
  root.emplace("daemonPid", json::Value(static_cast<double>(doc.daemonPid)));
  root.emplace("updatedAtUtc", json::Value(doc.updatedAtUtc));
  json::Array arr;
  for (const auto& rec : doc.hiddenWindows) {
    json::Object ho;
    char hwndBuf[32];
    std::snprintf(hwndBuf, sizeof(hwndBuf), "0x%016llX", static_cast<unsigned long long>(rec.hwnd));
    ho.emplace("hwnd", json::Value(std::string(hwndBuf)));
    ho.emplace("pid", json::Value(static_cast<double>(rec.pid)));
    ho.emplace("processCreateTimeUtc", json::Value(std::to_string(rec.processCreateTimeUtc)));
    ho.emplace("exePath", json::Value(rec.exePath));
    ho.emplace("ruleId", json::Value(rec.ruleId));
    ho.emplace("title", json::Value(rec.title));
    ho.emplace("wasMaximized", json::Value(rec.wasMaximized));
    ho.emplace("mutedByTrayNest", json::Value(rec.mutedByTrayNest));
    arr.push_back(json::Value(std::move(ho)));
  }
  root.emplace("hiddenWindows", json::Value(std::move(arr)));
  return json::Serialize(json::Value(std::move(root)), true);
}

std::optional<HiddenStateDocument> HiddenStateStore::Load() {
  const std::string text = ReadAll(path_);
  if (text.empty()) {
    return std::nullopt;
  }
  HiddenStateDocument doc;
  try {
    if (!ParseDocument(text, doc)) {
      return std::nullopt;
    }
  } catch (...) {
    return std::nullopt;
  }
  return doc;
}

bool HiddenStateStore::Save(const HiddenStateDocument& doc) {
  return AtomicWriteFileUtf8(path_, SerializeDocument(doc));
}

bool HiddenStateStore::ValidateProcessIdentity(const HiddenWindowRecord& record,
                                               std::uint32_t pid,
                                               std::int64_t createTimeUtc) {
  return record.pid == pid && record.processCreateTimeUtc == createTimeUtc;
}

}  // namespace traynest
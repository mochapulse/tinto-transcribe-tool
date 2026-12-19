#include "bench/catalog.hpp"

#include <filesystem>
#include <sstream>

#include "bench/metrics.hpp"
#include "json.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace tinto::bench {

namespace {
std::vector<std::string> SplitTabs(const std::string& line) {
  std::vector<std::string> fields;
  std::string current;
  for (char c : line) {
    if (c == '\t') {
      fields.push_back(current);
      current.clear();
    } else if (c != '\r') {
      current += c;
    }
  }
  fields.push_back(current);
  return fields;
}
}  // namespace

bool ParseCatalog(const std::string& text, std::vector<CatalogEntry>* entries, std::string* error) {
  entries->clear();
  std::istringstream in(text);
  std::string line;
  int number = 0;
  while (std::getline(in, line)) {
    ++number;
    if (line.empty() || line[0] == '#' || line == "\r") continue;
    if (line.rfind("id\t", 0) == 0) continue;  // header
    const auto fields = SplitTabs(line);
    auto fail = [&](const std::string& why) {
      *error = "catalog line " + std::to_string(number) + ": " + why;
      return false;
    };
    if (fields.size() != 6) return fail("expected 6 tab-separated fields, got " + std::to_string(fields.size()));
    CatalogEntry e;
    e.id = fields[0];
    e.task = fields[1];
    e.runtime = fields[2];
    e.weights = fields[3];
    e.reason = fields[5];
    if (e.id.empty()) return fail("empty id");
    if (e.task != "transcribe" && e.task != "diarize") return fail("task must be transcribe or diarize");
    if (fields[4] == "eligible") {
      e.eligible = true;
    } else if (fields[4] == "not-eligible") {
      e.eligible = false;
      if (e.reason.empty()) return fail("not-eligible entry needs a reason");
    } else {
      return fail("eligibility must be eligible or not-eligible");
    }
    for (const auto& other : *entries) {
      if (other.id == e.id) return fail("duplicate id " + e.id);
    }
    entries->push_back(std::move(e));
  }
  return true;
}

const char* ManifestStatusName(ManifestStatus status) {
  switch (status) {
    case ManifestStatus::kVerified: return "verified";
    case ManifestStatus::kMismatch: return "mismatch";
    case ManifestStatus::kNotInManifest: return "not-in-manifest";
    case ManifestStatus::kNoManifest: return "no-manifest";
  }
  return "no-manifest";
}

ManifestStatus CheckManifestJson(const std::string& manifest_json, const std::string& file_name,
                                 const std::string& actual_sha256, std::string* expected) {
  expected->clear();
  const json manifest = json::parse(manifest_json, nullptr, false);
  if (!manifest.is_object()) return ManifestStatus::kNoManifest;
  for (const auto& repo : manifest) {
    if (!repo.is_object() || !repo.contains("files") || !repo["files"].is_object()) continue;
    const auto& files = repo["files"];
    if (!files.contains(file_name) || !files[file_name].is_object()) continue;
    const auto& entry = files[file_name];
    if (!entry.contains("sha256") || !entry["sha256"].is_string()) continue;
    *expected = entry["sha256"].get<std::string>();
    return *expected == actual_sha256 ? ManifestStatus::kVerified : ManifestStatus::kMismatch;
  }
  return ManifestStatus::kNotInManifest;
}

ManifestStatus CheckManifestForFile(const std::string& model_file, const std::string& actual_sha256,
                                    std::string* expected) {
  expected->clear();
  std::error_code ec;
  fs::path dir = fs::absolute(model_file, ec).parent_path();
  for (int level = 0; level < 3 && !dir.empty(); ++level) {
    const fs::path candidate = dir / "MANIFEST.json";
    if (fs::is_regular_file(candidate, ec)) {
      std::string text;
      if (!ReadFile(candidate.string(), &text)) return ManifestStatus::kNoManifest;
      return CheckManifestJson(text, fs::path(model_file).filename().string(), actual_sha256, expected);
    }
    if (dir == dir.parent_path()) break;
    dir = dir.parent_path();
  }
  return ManifestStatus::kNoManifest;
}

std::string WhisperModelId(const std::string& model_file) {
  return "whisper.cpp/" + fs::path(model_file).stem().string();
}

bool GpuBackendInSystemInfo(const std::string& system_info) {
  // whisper prints "<BACKEND> : ..." or "<BACKEND> = 1" only for compiled-in backends.
  for (const char* backend : {"CUDA", "VULKAN", "Vulkan", "METAL", "Metal", "HIP", "SYCL"}) {
    for (const char* sep : {" : ", " = 1"}) {
      if (system_info.find(std::string(backend) + sep) != std::string::npos) return true;
    }
  }
  return false;
}

}  // namespace tinto::bench

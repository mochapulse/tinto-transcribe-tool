#include "tinto/bench_table.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <vector>

#include "json.hpp"
#include "tinto/paths.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace tinto {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

struct SchemaError {
  std::string message;
};

[[noreturn]] void Fail(const std::string& where, const std::string& what) {
  throw SchemaError{where + ": " + what};
}

const json& Field(const json& obj, const std::string& where, const char* key) {
  if (!obj.is_object()) Fail(where, "must be an object");
  const auto it = obj.find(key);
  if (it == obj.end()) Fail(where, std::string("missing field '") + key + "'");
  return *it;
}

std::string String(const json& obj, const std::string& where, const char* key,
                   bool allow_empty = false) {
  const json& v = Field(obj, where, key);
  if (!v.is_string()) Fail(where, std::string("'") + key + "' must be a string");
  const auto text = v.get<std::string>();
  if (text.empty() && !allow_empty) Fail(where, std::string("'") + key + "' must not be empty");
  return text;
}

double Number(const json& obj, const std::string& where, const char* key) {
  const json& v = Field(obj, where, key);
  if (!v.is_number()) Fail(where, std::string("'") + key + "' must be a number");
  const double value = v.get<double>();
  if (!std::isfinite(value) || value < 0) {
    Fail(where, std::string("'") + key + "' must be a finite number >= 0");
  }
  return value;
}

std::int64_t Integer(const json& obj, const std::string& where, const char* key) {
  const json& v = Field(obj, where, key);
  if (!v.is_number_integer() || v.get<std::int64_t>() < 0) {
    Fail(where, std::string("'") + key + "' must be an integer >= 0");
  }
  return v.get<std::int64_t>();
}

bool Bool(const json& obj, const std::string& where, const char* key) {
  const json& v = Field(obj, where, key);
  if (!v.is_boolean()) Fail(where, std::string("'") + key + "' must be true or false");
  return v.get<bool>();
}

std::string Device(const json& obj, const std::string& where) {
  const std::string device = String(obj, where, "device");
  if (device != "cpu" && device != "gpu") Fail(where, "'device' must be \"cpu\" or \"gpu\"");
  return device;
}

std::string Sha256(const json& obj, const std::string& where, const char* key) {
  const std::string hash = String(obj, where, key);
  const bool ok = hash.size() == 64 &&
                  std::all_of(hash.begin(), hash.end(), [](char c) {
                    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                  });
  if (!ok) Fail(where, std::string("'") + key + "' must be 64 lowercase hex characters");
  return hash;
}

BenchCandidate ParseCandidate(const json& obj, const std::string& where) {
  BenchCandidate c;
  c.id = String(obj, where, "id");
  const std::string kind = String(obj, where, "kind");
  if (kind == "transcription") c.kind = CandidateKind::kTranscription;
  else if (kind == "diarization") c.kind = CandidateKind::kDiarization;
  else Fail(where, "'kind' must be \"transcription\" or \"diarization\"");
  c.eligible = Bool(obj, where, "eligible");
  if (!c.eligible) {
    // Listed but never picked: only the reason is required.
    c.not_eligible_reason = String(obj, where, "not_eligible_reason");
    return c;
  }
  c.variant = String(obj, where, "variant", true);
  c.model_version = String(obj, where, "model_version");
  c.quantization = String(obj, where, "quantization", true);
  c.engine = String(obj, where, "engine");
  c.engine_version = String(obj, where, "engine_version");
  c.license = String(obj, where, "license");
  c.device = Device(obj, where);
  c.file_size_bytes = Integer(obj, where, "file_size_bytes");
  c.sha256 = Sha256(obj, where, "sha256");
  // The quality metric is named after the stage: "wer" or "der".
  c.error_rate = Number(obj, where, c.kind == CandidateKind::kTranscription ? "wer" : "der");
  c.peak_ram_mb = Number(obj, where, "peak_ram_mb");
  c.peak_vram_mb = Number(obj, where, "peak_vram_mb");
  c.reference_rtf = Number(obj, where, "reference_rtf");
  return c;
}

BenchProbe ParseProbe(const json& obj, const std::string& where) {
  BenchProbe p;
  p.id = String(obj, where, "id");
  p.sha256 = Sha256(obj, where, "sha256");
  p.file_size_bytes = Integer(obj, where, "file_size_bytes");
  p.clip_id = String(obj, where, "clip_id");
  p.clip_license = String(obj, where, "clip_license");
  p.clip_sha256 = Sha256(obj, where, "clip_sha256");
  // Optional: where the calibration clip is downloaded from (HTTPS only).
  if (const auto it = obj.find("clip_url"); it != obj.end()) {
    if (!it->is_string() || it->get<std::string>().rfind("https://", 0) != 0) {
      Fail(where, "'clip_url' must be an https:// URL");
    }
    p.clip_url = it->get<std::string>();
  }
  const json& list = Field(obj, where, "rtf");
  if (!list.is_array()) Fail(where, "'rtf' must be an array");
  for (std::size_t i = 0; i < list.size(); ++i) {
    const std::string here = where + ".rtf[" + std::to_string(i) + "]";
    ProbeRtf r;
    r.machine_key = String(list[i], here, "machine_key");
    r.device = Device(list[i], here);
    r.rtf = Number(list[i], here, "rtf");
    p.rtf.push_back(std::move(r));
  }
  return p;
}

fs::path ExecutableDir() {
#ifdef _WIN32
  std::wstring buffer(MAX_PATH, L'\0');
  while (true) {
    const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (n == 0) return {};
    if (n < buffer.size()) {
      buffer.resize(n);
      return fs::path(buffer).parent_path();
    }
    buffer.resize(buffer.size() * 2);
  }
#else
  std::error_code ec;
  const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
  return ec ? fs::path() : exe.parent_path();
#endif
}

bool IsFile(const fs::path& p) {
  std::error_code ec;
  return fs::is_regular_file(p, ec);
}

bool BetterToPick(const BenchCandidate& a, const BenchCandidate& b) {
  if (a.reference_rtf != b.reference_rtf) return a.reference_rtf < b.reference_rtf;
  if (a.file_size_bytes != b.file_size_bytes) return a.file_size_bytes < b.file_size_bytes;
  return a.id < b.id;
}

StageSelection SelectStage(const BenchTable& table, const Profile& hw, CandidateKind kind) {
  std::vector<std::size_t> fitting;
  for (std::size_t i = 0; i < table.candidates.size(); ++i) {
    const auto& c = table.candidates[i];
    if (c.kind == kind && c.eligible && FitsHardware(c, hw)) fitting.push_back(i);
  }
  StageSelection out;
  if (fitting.empty()) return out;

  double best = table.candidates[fitting[0]].error_rate;
  for (auto i : fitting) best = std::min(best, table.candidates[i].error_rate);
  const double limit = best * (1.0 + kWerTolerance) + 1e-12;
  for (auto i : fitting) {
    if (table.candidates[i].error_rate <= limit) out.finalists.push_back(i);
  }
  std::sort(out.finalists.begin(), out.finalists.end(), [&](std::size_t a, std::size_t b) {
    return BetterToPick(table.candidates[a], table.candidates[b]);
  });
  out.pick = static_cast<int>(out.finalists.front());
  return out;
}

}  // namespace

const char* ToString(CandidateKind kind) {
  return kind == CandidateKind::kTranscription ? "transcription" : "diarization";
}

bool ParseBenchTable(const std::string& text, BenchTable& table, std::string& error) {
  try {
    const json doc = json::parse(text);
    const std::string top = "table";
    BenchTable out;
    const json& version = Field(doc, top, "schema_version");
    if (!version.is_number_integer() || (version.get<int>() != 1 && version.get<int>() != 2)) {
      Fail("table", "unsupported 'schema_version' (this build reads versions 1 and 2)");
    }
    out.schema_version = version.get<int>();
    out.generated = String(doc, "table", "generated");
    out.tinto_version = String(doc, "table", "tinto_version");
    out.probe = ParseProbe(Field(doc, "table", "probe"), "probe");
    const json& list = Field(doc, top, "candidates");
    if (!list.is_array()) Fail("table", "'candidates' must be an array");
    std::set<std::string> seen;
    std::set<std::pair<std::string, std::string>> seen_devices;
    for (std::size_t i = 0; i < list.size(); ++i) {
      auto c = ParseCandidate(list[i], "candidates[" + std::to_string(i) + "]");
      const bool existing = !seen.insert(c.id).second;
      const bool duplicate_device = !seen_devices.emplace(c.id, c.device).second;
      if ((out.schema_version == 1 && existing) ||
          (out.schema_version == 2 && (duplicate_device || (existing && !c.eligible)))) {
        Fail("candidates[" + std::to_string(i) + "]", "duplicate id/device for '" + c.id + "'");
      }
      if (out.schema_version == 2 && existing) {
        for (const auto& previous : out.candidates) {
          if (previous.id == c.id && (!previous.eligible || previous.kind != c.kind ||
              previous.sha256 != c.sha256 || previous.file_size_bytes != c.file_size_bytes ||
              previous.engine != c.engine || previous.model_version != c.model_version ||
              previous.quantization != c.quantization || previous.variant != c.variant)) {
            Fail("candidates[" + std::to_string(i) + "]", "inconsistent model identity for '" + c.id + "'");
          }
        }
      }
      out.candidates.push_back(std::move(c));
    }
    table = std::move(out);
    return true;
  } catch (const SchemaError& e) {
    error = e.message;
  } catch (const json::exception& e) {
    error = std::string("not valid JSON: ") + e.what();
  }
  return false;
}

bool LoadBenchTable(const fs::path& path, BenchTable& table, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    error = "cannot read " + path.string();
    return false;
  }
  std::ostringstream text;
  text << in.rdbuf();
  if (!ParseBenchTable(text.str(), table, error)) {
    error = path.string() + ": " + error;
    return false;
  }
  return true;
}

fs::path FindBenchTablePath() {
  if (const char* env = std::getenv("TINTO_BENCH_TABLE"); env != nullptr && env[0] != '\0') {
    return IsFile(env) ? fs::path(env) : fs::path();
  }
  if (const auto user = paths::home() / "bench-table.json"; IsFile(user)) return user;
  if (const auto dir = ExecutableDir(); !dir.empty()) {
    for (const auto& candidate : {dir / "bench-table.json",
                                  dir.parent_path() / "share" / "tinto" / "bench-table.json"}) {
      if (IsFile(candidate)) return candidate;
    }
  }
  return {};
}

bool FitsHardware(const BenchCandidate& c, const Profile& hw) {
  if (hw.ram_gb <= 0) return false;
  if (c.peak_ram_mb > kFitFraction * hw.ram_gb * 1024.0) return false;
  if (c.device == "gpu") {
    if (!hw.gpu_backend_available || hw.accel == "cpu" || hw.vram_mb <= 0) return false;
    return c.peak_vram_mb <= kFitFraction * hw.vram_mb;
  }
  return true;
}

Selection Lookup(const BenchTable& table, const Profile& hw) {
  return {SelectStage(table, hw, CandidateKind::kTranscription),
          SelectStage(table, hw, CandidateKind::kDiarization)};
}

DefaultPick BuiltinDefaultPick(const Profile& hw) {
  // Previous rule, reduced to one model per machine: GPU or 8+ cores -> turbo,
  // 4+ cores -> small, else base; under 3 GB of RAM everything is capped at base.
  DefaultPick pick;
  pick.diarization = kBuiltinDiarizationModel;
  if (hw.ram_gb < 3) pick.transcription = "base";
  else if (hw.accel != "cpu" || hw.cores_physical >= 8) pick.transcription = "large-v3-turbo";
  else if (hw.cores_physical >= 4) pick.transcription = "small";
  else pick.transcription = "base";
  return pick;
}

}  // namespace tinto

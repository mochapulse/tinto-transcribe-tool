#include "bench/results.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>

#include "bench/sha256.hpp"
#include "bench/text.hpp"
#include "json.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace tinto::bench {
namespace {

std::tm UtcTm(std::time_t t) {
  std::tm out{};
#ifdef _WIN32
  gmtime_s(&out, &t);
#else
  gmtime_r(&t, &out);
#endif
  return out;
}

double ToMb(std::int64_t bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); }

json HardwareJson(const Hardware& h) {
  return {{"cpu", h.cpu}, {"threads", h.threads}, {"ram_gb", h.ram_gb},
          {"gpu", h.gpu}, {"accel", h.accel},     {"vram_mb", h.vram_mb}};
}

bool WriteExclusive(const fs::path& path, const std::string& contents) {
  FILE* file = std::fopen(path.string().c_str(), "wbx");
  if (!file) return false;
  const bool ok = std::fwrite(contents.data(), 1, contents.size(), file) == contents.size();
  return (std::fclose(file) == 0) && ok;
}

}  // namespace

std::string MachineKey(const Hardware& h) {
  const std::string canonical = h.cpu + "|" + std::to_string(h.threads) + "|" +
                                std::to_string(h.ram_gb) + "|" + h.gpu + "|" + h.accel + "|" +
                                std::to_string(h.vram_mb);
  return "m-" + Sha256Hex(canonical).substr(0, 12);
}

FitResult FitGate(std::int64_t peak_ram_bytes, std::int64_t free_ram_bytes, bool vram_known,
                  std::int64_t peak_vram_mb, std::int64_t free_vram_mb, double fraction) {
  FitResult result;
  if (free_ram_bytes > 0 && static_cast<double>(peak_ram_bytes) > fraction * free_ram_bytes) {
    result.ok = false;
    result.reason = "peak RAM " + std::to_string(static_cast<long long>(ToMb(peak_ram_bytes))) +
                    " MB exceeds " + std::to_string(static_cast<int>(fraction * 100)) +
                    "% of free RAM " + std::to_string(static_cast<long long>(ToMb(free_ram_bytes))) + " MB";
  }
  if (vram_known && free_vram_mb > 0 && static_cast<double>(peak_vram_mb) > fraction * free_vram_mb) {
    result.ok = false;
    if (!result.reason.empty()) result.reason += "; ";
    result.reason += "peak VRAM " + std::to_string(peak_vram_mb) + " MB exceeds " +
                     std::to_string(static_cast<int>(fraction * 100)) + "% of free VRAM " +
                     std::to_string(free_vram_mb) + " MB";
  }
  return result;
}

FitResult WeightsFit(std::int64_t weights_bytes, bool uses_gpu, std::int64_t free_ram_bytes,
                     bool vram_known, std::int64_t free_vram_mb) {
  if (uses_gpu) return FitGate(0, 0, vram_known, weights_bytes / (1024 * 1024), free_vram_mb);
  return FitGate(weights_bytes, free_ram_bytes, false, 0, 0);
}

std::string UtcNowIso() {
  const std::tm tm = UtcTm(std::time(nullptr));
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

std::string MakeRunId(const std::string& seed) {
  const auto now = std::chrono::system_clock::now();
  const std::tm tm = UtcTm(std::chrono::system_clock::to_time_t(now));
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y%m%dT%H%M%SZ", &tm);
  const auto nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
  static int counter = 0;
  const std::string digest = Sha256Hex(seed + "|" + std::to_string(nanos) + "|" + std::to_string(++counter));
  return std::string(buf) + "-" + digest.substr(0, 8);
}

std::string BuildRunRecordJson(const RunInputs& in, const Measurement& m, const Reference& ref) {
  const bool transcribe = in.task == Task::kTranscribe;
  FitResult fit;
  std::string status = "error";
  if (m.ok) {
    fit = FitGate(m.peak_ram_bytes, m.free_ram_bytes, m.vram_available, m.peak_vram_mb, m.free_vram_mb);
    status = fit.ok ? "ok" : "does-not-fit";
  } else if (m.does_not_fit) {
    fit.ok = false;
    fit.reason = m.error;
    status = "does-not-fit";
  }

  json metrics = {{"load_sec", m.load_sec}, {"wall_sec", m.wall_sec}, {"audio_sec", m.audio_sec},
                  {"rtf", Rtf(m.wall_sec, m.audio_sec)},
                  {"peak_ram_mb", ToMb(m.peak_ram_bytes)},
                  {"peak_vram_mb", m.vram_available ? json(m.peak_vram_mb) : json(nullptr)}};
  metrics["gpu_utilization"] = json::array();
  for (const auto& sample : m.gpu_utilization)
    metrics["gpu_utilization"].push_back({{"elapsed_ms", sample.first}, {"percent", sample.second < 0 ? json(nullptr) : json(sample.second)}});
  json output = json::object();
  if (m.ok && transcribe) {
    metrics["wer"] = Wer(ref.text, m.transcript.text);
    const double eter = EnglishTermErrorRate(ref.text, m.transcript.text);
    metrics["english_term_error_rate"] = eter < 0 ? json(nullptr) : json(eter);
    metrics["reference_english_share"] = EnglishShare(ref.text);
    json segments = json::array();
    for (const auto& s : m.transcript.segments) {
      segments.push_back({{"start", s.start}, {"end", s.end}, {"text", s.text}});
    }
    output = {{"text", m.transcript.text}, {"segments", segments}};
  } else if (m.ok) {
    if (ref.has_turns) {
      const DerResult der = Der(ref.turns, m.turns);
      metrics["der"] = der.der;
      metrics["der_miss_sec"] = der.miss;
      metrics["der_false_alarm_sec"] = der.false_alarm;
      metrics["der_confusion_sec"] = der.confusion;
      metrics["reference_speakers"] = der.reference_speakers;
      metrics["hypothesis_speakers"] = der.hypothesis_speakers;
      metrics["speaker_count_error"] = der.speaker_count_error;
    } else {
      std::set<std::string> speakers;
      for (const auto& t : m.turns) speakers.insert(t.speaker);
      metrics["hypothesis_speakers"] = static_cast<int>(speakers.size());
    }
    json turns = json::array();
    for (const auto& t : m.turns) turns.push_back({{"start", t.start}, {"end", t.end}, {"speaker", t.speaker}});
    output = {{"turns", turns}};
  }

  json settings = json::object();
  for (const auto& kv : in.settings) settings[kv.first] = kv.second;

  json record = {
      {"schema_version", kResultsSchemaVersion},
      {"run_id", in.run_id},
      {"status", status},
      {"error", m.ok ? json(nullptr) : json(m.error)},
      {"task", TaskName(in.task)},
      {"runner", in.runner},
      {"machine_key", MachineKey(in.hardware)},
      {"hardware", HardwareJson(in.hardware)},
      {"tool", {{"tinto_version", in.tinto_version}, {"git_commit", in.git_commit},
                {"normalization", kNormalizationVersion}}},
      {"timestamps", {{"started_utc", in.started_utc}, {"finished_utc", in.finished_utc}}},
      {"inputs",
       {{"audio_name", in.audio_name},
        {"audio_sha256", in.audio_sha256},
        {"reference_sha256", in.reference_sha256},
        {"model",
         {{"id", in.model.id}, {"file", fs::path(in.model.file).filename().string()},
          {"file_sha256", in.model_file_sha256}, {"size_bytes", in.model.size_bytes}}},
        {"settings", settings}}},
      {"fit",
       {{"ok", fit.ok}, {"reason", fit.reason}, {"limit_fraction", kFitFraction},
        {"free_ram_mb", ToMb(m.free_ram_bytes)},
        {"free_vram_mb", m.vram_available ? json(m.free_vram_mb) : json(nullptr)}}},
      {"metrics", metrics},
      {"output", output}};
  return record.dump(2) + "\n";
}

bool WriteRun(const std::string& results_root, const Hardware& hardware, const std::string& run_id,
              const std::string& record_json, std::string* run_path, std::string* error) {
  try {
    const fs::path machine_dir = fs::path(results_root) / MachineKey(hardware);
    fs::create_directories(machine_dir / "runs");
    const fs::path machine_file = machine_dir / "machine.json";
    if (!fs::exists(machine_file)) {
      json machine = {{"schema_version", kResultsSchemaVersion},
                      {"machine_key", MachineKey(hardware)},
                      {"hardware", HardwareJson(hardware)}};
      WriteExclusive(machine_file, machine.dump(2) + "\n");
    }
    const fs::path run_file = machine_dir / "runs" / (run_id + ".json");
    if (!WriteExclusive(run_file, record_json)) {
      if (error) *error = "run file already exists or cannot be created: " + run_file.string();
      return false;
    }
    // latest.json is only a pointer; replace it atomically via a temporary file.
    const fs::path temp = machine_dir / ("latest.json.tmp-" + run_id);
    {
      std::ofstream out(temp, std::ios::binary);
      out << json({{"schema_version", kResultsSchemaVersion}, {"run_id", run_id},
                   {"file", "runs/" + run_id + ".json"}}).dump(2) << "\n";
    }
    fs::rename(temp, machine_dir / "latest.json");
    if (run_path) *run_path = run_file.string();
    return true;
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return false;
  }
}

bool ParseCandidate(const std::string& record_json, Candidate* c) {
  const json record = json::parse(record_json, nullptr, false);
  if (record.is_discarded() || !record.is_object()) return false;
  try {
    c->run_id = record.at("run_id").get<std::string>();
    c->status = record.at("status").get<std::string>();
    c->model_id = record.at("inputs").at("model").at("id").get<std::string>();
    c->model_size_bytes = record.at("inputs").at("model").at("size_bytes").get<std::int64_t>();
    const json& metrics = record.at("metrics");
    c->rtf = metrics.at("rtf").get<double>();
    if (c->status == "error") return true;
    const std::string key = record.at("task").get<std::string>() == "transcribe" ? "wer" : "der";
    // A model refused before loading (does-not-fit) has no quality metric.
    if (c->status != "ok" && !metrics.contains(key)) return true;
    c->quality = metrics.at(key).get<double>();
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

std::vector<Candidate> LoadCandidates(const std::string& results_root, const std::string& machine_key,
                                      Task task) {
  std::vector<Candidate> out;
  const fs::path runs = fs::path(results_root) / machine_key / "runs";
  if (!fs::is_directory(runs)) return out;
  std::vector<fs::path> files;
  for (const auto& entry : fs::directory_iterator(runs)) {
    if (entry.path().extension() == ".json") files.push_back(entry.path());
  }
  std::sort(files.begin(), files.end());
  for (const auto& file : files) {
    std::string text;
    if (!ReadFile(file.string(), &text)) continue;
    const json record = json::parse(text, nullptr, false);
    if (record.is_discarded() || record.value("task", "") != TaskName(task)) continue;
    Candidate c;
    if (ParseCandidate(text, &c)) out.push_back(c);
  }
  return out;
}

Selection Select(const std::vector<Candidate>& candidates, double tolerance) {
  Selection selection;
  std::vector<int> fitting;
  for (std::size_t i = 0; i < candidates.size(); ++i) {
    if (candidates[i].status == "ok") fitting.push_back(static_cast<int>(i));
  }
  if (fitting.empty()) {
    selection.rule = "none-fit";
    return selection;
  }
  double best = candidates[fitting[0]].quality;
  for (int i : fitting) best = std::min(best, candidates[i].quality);
  std::vector<int> close;
  for (int i : fitting) {
    if (candidates[i].quality <= best * (1.0 + tolerance) + 1e-12) close.push_back(i);
  }
  int pick = close[0];
  for (int i : close) {
    const Candidate& a = candidates[i];
    const Candidate& b = candidates[pick];
    const bool faster = a.rtf < b.rtf - 1e-12;
    const bool same_speed = std::fabs(a.rtf - b.rtf) <= 1e-12;
    if (faster || (same_speed && a.model_size_bytes < b.model_size_bytes)) pick = i;
  }
  selection.index = pick;
  if (fitting.size() == 1) {
    selection.rule = "only-fitting-candidate";
  } else if (close.size() == 1) {
    selection.rule = "best-quality";
  } else {
    // Several models are within tolerance: was the winner decided by speed or by size?
    int equally_fast = 0;
    for (int i : close) {
      if (std::fabs(candidates[i].rtf - candidates[pick].rtf) <= 1e-12) ++equally_fast;
    }
    selection.rule = equally_fast > 1 ? "tie-smaller-model" : "fastest-within-tolerance";
  }
  return selection;
}

}  // namespace tinto::bench

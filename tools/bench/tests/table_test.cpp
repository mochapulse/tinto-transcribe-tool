// bench-table generator and validator (T20): hand-built records, determinism, refusals, the
// committed real table and its hardware lookups. argv[1] = committed data/bench-table.json,
// argv[2] = the bench-table executable (command-line round trip).
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "bench/sha256.hpp"
#include "bench/table.hpp"
#include "check.hpp"
#include "json.hpp"
#include "tinto/bench_table.hpp"

using namespace tinto::bench;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

constexpr std::int64_t kMb = 1024 * 1024;
const std::string kShaSmall(64, 'a'), kShaBig(64, 'b'), kShaProbe(64, 'c'), kClipSha(64, 'd');

// One transcription run of `model` (catalog id) on tier/condition, as the harness records it.
std::string Rec(const std::string& run_id, const std::string& model, std::int64_t size, const std::string& sha,
                const std::string& tier, const std::string& condition, const std::string& kind, double wer,
                double rtf, double ram_mb, const std::string& accel = "cpu", const std::string& started = "2026-12-19T05:00:00Z",
                double vram_mb = 0) {
  json record = {{"run_id", run_id}, {"task", "transcribe"}, {"status", "ok"}, {"error", nullptr},
                 {"tool", {{"git_commit", "abc"}, {"tinto_version", "0.2.0"}}},
                 {"timestamps", {{"started_utc", started}}},
                 {"inputs", {{"audio_name", "a.wav"},
                             {"model", {{"id", model}, {"size_bytes", size}, {"file_sha256", sha}}},
                             {"settings", {{"tag.tier", tier}, {"tag.condition", condition}, {"tag.reference_kind", kind},
                                           {"accel_used", accel}}}}},
                 {"metrics", {{"rtf", rtf}, {"load_sec", 1.0}, {"audio_sec", 100.0}, {"peak_ram_mb", ram_mb},
                              {"peak_vram_mb", vram_mb}, {"wer", wer}}}};
  if (accel == "cuda") {
    record["metrics"]["gpu_utilization"] = json::array();
    for (int ms = 0; ms <= static_cast<int>((1 + 100 * rtf) * 1000); ms += 1000)
      record["metrics"]["gpu_utilization"].push_back({{"elapsed_ms", ms}, {"percent", 50}});
  }
  return record.dump();
}

RunRecord P(const std::string& text) {
  RunRecord r;
  CHECK(ParseRunRecord(text, &r));
  return r;
}

const char* kManifest = R"({
 "ggerganov/whisper.cpp": {"license": "mit", "files": {
   "ggml-small-q5_1.bin": {"size": 190085487, "sha256": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
   "ggml-large-v3-turbo-q5_0.bin": {"size": 574041195, "sha256": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"},
   "ggml-base-q5_1.bin": {"size": 59707625, "sha256": "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"}}}
})";

std::vector<CatalogEntry> Catalog() {
  std::vector<CatalogEntry> c;
  auto add = [&](const std::string& id, const std::string& task, const std::string& weights, bool eligible, const std::string& reason) {
    CatalogEntry e;
    e.id = id; e.task = task; e.runtime = task == "transcribe" ? "whisper.cpp" : "sherpa-onnx";
    e.weights = weights; e.eligible = eligible; e.reason = reason;
    c.push_back(e);
  };
  add("whisper.cpp/ggml-small-q5_1", "transcribe", "whisper.cpp/ggml-small-q5_1.bin", true, "");
  add("whisper.cpp/ggml-large-v3-turbo-q5_0", "transcribe", "whisper.cpp/ggml-large-v3-turbo-q5_0.bin", true, "");
  add("whisper.cpp/ggml-base-q5_1", "transcribe", "whisper.cpp/ggml-base-q5_1.bin", true, "");
  add("nemo/canary-1b-v2", "transcribe", "", false, "no ONNX export");
  add("cohere/transcribe", "transcribe", "", false, "gated");
  add("sherpa-onnx-baseline", "diarize", "", true, "");
  add("pyannote-community-1", "diarize", "", false, "PyTorch weights only");
  return c;
}

std::vector<RunRecord> Records() {
  const std::int64_t small = 190085487, big = 574041195, base = 59707625;
  std::vector<std::string> text = {
      // small: WER D 0.10, C 0.20 (tier means; two conditions in C), RTF D 0.4, C 0.6
      Rec("r01", "whisper.cpp/ggml-small-q5_1", small, kShaSmall, "D", "clean-pr", "public", 0.10, 0.4, 500),
      Rec("r02", "whisper.cpp/ggml-small-q5_1", small, kShaSmall, "C", "snr10-pr", "public", 0.15, 0.6, 600),
      Rec("r03", "whisper.cpp/ggml-small-q5_1", small, kShaSmall, "C", "snr0-pr", "public", 0.25, 0.6, 610),
      // silver tier A: never decides the WER, but its peak RAM still counts
      Rec("r04", "whisper.cpp/ggml-small-q5_1", small, kShaSmall, "A", "real", "silver", 0.90, 5.0, 900),
      Rec("r05", "whisper.cpp/ggml-large-v3-turbo-q5_0", big, kShaBig, "D", "clean-pr", "public", 0.08, 0.8, 1500, "cpu", "2026-12-19T06:00:00Z"),
      Rec("r06", "whisper.cpp/ggml-large-v3-turbo-q5_0", big, kShaBig, "C", "snr10-pr", "public", 0.12, 0.9, 1600),
      Rec("r07", "whisper.cpp/ggml-large-v3-turbo-q5_0", big, kShaBig, "C", "snr0-pr", "public", 0.16, 0.9, 1700),
      Rec("r08", "whisper.cpp/ggml-base-q5_1", base, kShaProbe, "D", "clean-pr", "public", 0.30, 0.04, 300),
      Rec("r09", "whisper.cpp/ggml-base-q5_1", base, kShaProbe, "C", "snr10-pr", "public", 0.30, 0.06, 300),
      Rec("r10", "whisper.cpp/ggml-base-q5_1", base, kShaProbe, "C", "snr0-pr", "public", 0.30, 0.06, 300)};
  std::vector<RunRecord> out;
  for (const auto& t : text) out.push_back(P(t));
  return out;
}

TableConfig Config() {
  TableConfig c;
  MachineData m;
  m.key = "m-aaaaaaaaaaaa";
  m.hardware.cpu = "test cpu";
  m.hardware.threads = 8;
  m.hardware.ram_gb = 16;
  m.hardware.accel = "cpu";
  m.records = Records();
  c.machines.push_back(m);
  c.reference_machine = m.key;
  c.engine_version = "deadbeef";
  c.catalog = Catalog();
  c.weights_manifest_json = kManifest;
  c.clip = {"clip-1", "CC-BY-SA-4.0", kClipSha, 960044, ""};
  return c;
}

std::string Build(const TableConfig& config, std::vector<std::string>* warnings = nullptr) {
  std::string text, error;
  std::vector<std::string> local;
  const bool ok = BuildBenchTableJson(config, &text, warnings ? warnings : &local, &error);
  if (!ok) std::cerr << "build failed: " << error << "\n";
  CHECK(ok);
  return text;
}

std::string BuildError(const TableConfig& config) {
  std::string text, error;
  std::vector<std::string> warnings;
  CHECK(!BuildBenchTableJson(config, &text, &warnings, &error));
  return error;
}

const tinto::BenchCandidate* Find(const tinto::BenchTable& t, const std::string& id) {
  for (const auto& c : t.candidates) if (c.id == id) return &c;
  return nullptr;
}

tinto::Profile Hw(int ram_gb, int vram_mb, const std::string& accel) {
  tinto::Profile p;
  p.ram_gb = ram_gb;
  p.vram_mb = vram_mb;
  p.accel = accel;
  p.gpu_backend_available = p.accel != "cpu";
  return p;
}

std::string PickId(const tinto::BenchTable& t, const tinto::Profile& hw) {
  const auto s = tinto::Lookup(t, hw);
  return s.transcription.pick < 0 ? std::string("none") : t.candidates[s.transcription.pick].id;
}

void TestGenerate() {
  std::vector<std::string> warnings;
  const std::string text = Build(Config(), &warnings);
  tinto::BenchTable table;
  std::string error;
  CHECK(tinto::ParseBenchTable(text, table, error));  // the schema the product reads
  const json doc = json::parse(text);
  CHECK_EQ(doc["generated"].get<std::string>(), std::string("2026-12-19T06:00:00Z"));  // newest run start
  CHECK_EQ(doc["tinto_version"].get<std::string>(), std::string("0.2.0"));
  CHECK(doc["provisional"].get<bool>());  // no tier B
  CHECK_EQ(doc["deciding_tiers"].dump(), std::string("[\"D\",\"C\"]"));
  CHECK_EQ(doc["selection_variant"].get<std::string>(), std::string("whole"));
  CHECK_EQ(doc["records"]["count"].get<int>(), 10);

  const auto* small = Find(table, "ggml-small-q5_1");
  CHECK(small != nullptr);
  if (small) {
    CHECK_NEAR(small->error_rate, (0.10 + 0.20) / 2, 1e-9);  // tiers D and C, never the silver tier A
    CHECK_NEAR(small->reference_rtf, (0.4 + 0.6) / 2, 1e-9);
    CHECK_NEAR(small->peak_ram_mb, 900, 1e-9);  // maximum over every tier, silver included
    CHECK_EQ(small->file_size_bytes, std::int64_t(190085487));
    CHECK_EQ(small->sha256, kShaSmall);
    CHECK_EQ(small->model_version, std::string("small"));
    CHECK_EQ(small->quantization, std::string("q5_1"));
    CHECK_EQ(small->variant, std::string("q5_1"));
    CHECK_EQ(small->engine, std::string("whisper.cpp"));
    CHECK_EQ(small->engine_version, std::string("deadbeef"));
    CHECK_EQ(small->license, std::string("mit"));
    CHECK_EQ(small->device, std::string("cpu"));
  }
  const auto* turbo = Find(table, "ggml-large-v3-turbo-q5_0");
  CHECK(turbo != nullptr);
  if (turbo) CHECK_EQ(turbo->model_version, std::string("large-v3-turbo"));
  // Listed-only entries keep their reason and never carry numbers.
  const auto* canary = Find(table, "nemo-canary-1b-v2");
  CHECK(canary != nullptr && !canary->eligible && canary->not_eligible_reason == "no ONNX export");
  CHECK(Find(table, "cohere-transcribe") != nullptr);
  CHECK(Find(table, "pyannote-community-1") != nullptr);
  // An eligible diarization candidate without a DER is omitted with a warning, not given a made-up error rate.
  CHECK(Find(table, "sherpa-onnx-baseline") == nullptr);
  CHECK(std::any_of(warnings.begin(), warnings.end(), [](const std::string& w) { return w.find("sherpa-onnx-baseline") == 0; }));

  CHECK_EQ(table.probe.id, std::string("ggml-base-q5_1"));
  CHECK_EQ(table.probe.sha256, kShaProbe);
  CHECK_EQ(table.probe.clip_sha256, kClipSha);
  CHECK_EQ(table.probe.clip_license, std::string("CC-BY-SA-4.0"));
  CHECK_EQ(table.probe.rtf.size(), std::size_t(1));
  if (!table.probe.rtf.empty()) {
    CHECK_EQ(table.probe.rtf[0].machine_key, std::string("m-aaaaaaaaaaaa"));
    CHECK_EQ(table.probe.rtf[0].device, std::string("cpu"));
    CHECK_NEAR(table.probe.rtf[0].rtf, 0.05, 1e-9);
  }
  CHECK(table.probe.clip_url.empty());

  const Validation v = ValidateBenchTable(text);
  CHECK(v.ok());
  CHECK(std::any_of(v.warnings.begin(), v.warnings.end(), [](const std::string& w) { return w.find("clip_url") != std::string::npos; }));
  CHECK(std::any_of(v.warnings.begin(), v.warnings.end(), [](const std::string& w) { return w.find("provisional") != std::string::npos; }));
}

void TestDeterminism() {
  const std::string first = Build(Config());
  CHECK_EQ(first, Build(Config()));  // same records, byte-identical table
  TableConfig shuffled = Config();
  std::reverse(shuffled.machines[0].records.begin(), shuffled.machines[0].records.end());
  std::reverse(shuffled.catalog.begin(), shuffled.catalog.end());
  CHECK_EQ(first, Build(shuffled));  // neither record order nor catalog order matters
  TableConfig combined = Config();
  const auto cpu_records = combined.machines[0].records;
  for (auto record : cpu_records) {
    record.run_id += "-gpu";
    record.accel = "cuda";
    record.rtf *= 0.5;
    record.peak_vram_mb = 500;
    for (int ms = 0; ms <= static_cast<int>((record.load_sec + record.audio_sec * record.rtf) * 1000); ms += 1000)
      record.gpu_utilization.emplace_back(ms, 50);
    combined.machines[0].records.push_back(record);
  }
  for (const auto* backend : {"metal", "vulkan", "rocm", "gpu"}) {
    TableConfig ambiguous = combined;
    ambiguous.machines[0].records.back().accel = backend;
    CHECK(BuildError(ambiguous).find("explicit CUDA") != std::string::npos);
  }
  auto has_small_gpu = [](const std::string& text) {
    const auto doc = json::parse(text);
    for (const auto& c : doc.at("candidates"))
      if (c.value("id", "") == "ggml-small-q5_1" && c.value("device", "") == "gpu") return true;
    return false;
  };
  TableConfig missing = combined;
  for (auto& r : missing.machines[0].records)
    if (r.accel == "cuda" && r.model_id == "whisper.cpp/ggml-small-q5_1") r.gpu_utilization.clear();
  CHECK(!has_small_gpu(Build(missing)));
  missing.device = "gpu";
  CHECK(!has_small_gpu(Build(missing)));
  TableConfig invalid = combined;
  for (auto& r : invalid.machines[0].records)
    if (r.accel == "cuda" && r.model_id == "whisper.cpp/ggml-small-q5_1" && !r.gpu_utilization.empty())
      r.gpu_utilization[0].second = -1;
  CHECK(!has_small_gpu(Build(invalid)));
  TableConfig gap = combined;
  for (auto& r : gap.machines[0].records)
    if (r.accel == "cuda" && r.model_id == "whisper.cpp/ggml-small-q5_1" && r.gpu_utilization.size() > 3)
      r.gpu_utilization.erase(r.gpu_utilization.begin() + 1);
  CHECK(!has_small_gpu(Build(gap)));
  TableConfig saturated = combined;
  for (auto& r : saturated.machines[0].records)
    if (r.accel == "cuda" && r.model_id == "whisper.cpp/ggml-small-q5_1")
      for (auto& sample : r.gpu_utilization) sample.second = 98;
  CHECK(!has_small_gpu(Build(saturated)));
  TableConfig reset = saturated;
  for (auto& r : reset.machines[0].records)
    if (r.accel == "cuda" && r.model_id == "whisper.cpp/ggml-small-q5_1")
      for (std::size_t i = 9; i < r.gpu_utilization.size(); i += 10) r.gpu_utilization[i].second = 97;
  CHECK(has_small_gpu(Build(reset)));
  const std::string combined_text = Build(combined);
  CHECK_EQ(combined_text, Build(combined));
  std::reverse(combined.machines[0].records.begin(), combined.machines[0].records.end());
  CHECK_EQ(combined_text, Build(combined));
  tinto::BenchTable parsed;
  std::string parse_error;
  CHECK(tinto::ParseBenchTable(combined_text, parsed, parse_error));
  CHECK_EQ(parsed.schema_version, 2);
  const auto serialized = nlohmann::ordered_json::parse(combined_text).dump(2) + "\n";
  CHECK_EQ(serialized, combined_text);
  tinto::BenchTable reparsed;
  CHECK(tinto::ParseBenchTable(serialized, reparsed, parse_error));
  CHECK_EQ(reparsed.schema_version, 2);
  CHECK_EQ(reparsed.candidates.size(), parsed.candidates.size());
  int cpu_count = 0, gpu_count = 0;
  for (const auto& c : parsed.candidates) {
    if (c.id != "ggml-small-q5_1") continue;
    if (c.device == "cpu") { ++cpu_count; CHECK_NEAR(c.reference_rtf, 0.5, 1e-9); }
    if (c.device == "gpu") { ++gpu_count; CHECK_NEAR(c.reference_rtf, 0.25, 1e-9); }
  }
  CHECK_EQ(cpu_count, 1);
  CHECK_EQ(gpu_count, 1);
  CHECK_EQ(parsed.probe.rtf.size(), std::size_t(2));
  CHECK_EQ(json::parse(first)["schema_version"].get<int>(), 1);
  // A different record changes the table (the digest and the numbers are not constants).
  TableConfig changed = Config();
  changed.machines[0].records[0].wer = 0.5;
  CHECK(first != Build(changed));
  CHECK(first.back() == '\n');
}

void TestRefusals() {
  // The records and the weights manifest must describe the same file.
  TableConfig bad_hash = Config();
  bad_hash.machines[0].records[0].model_sha256 = std::string(64, 'e');
  CHECK(BuildError(bad_hash).find("different model file") != std::string::npos);
  TableConfig bad_size = Config();
  bad_size.machines[0].records[0].size_bytes += 1;
  CHECK(BuildError(bad_size).find("different model file") != std::string::npos);
  // Incomplete GPU data cannot produce a combined table; explicit CPU still works.
  TableConfig both = Config();
  both.machines[0].records.push_back(P(Rec("r11", "whisper.cpp/ggml-small-q5_1", 190085487, kShaSmall, "D", "clean-pr", "public",
                                           0.10, 0.1, 500, "cuda")));
  std::vector<std::string> gpu_warnings;
  const auto fallback_text = Build(both, &gpu_warnings);
  const auto fallback = json::parse(fallback_text);
  CHECK_EQ(fallback.at("schema_version").get<int>(), 1);
  tinto::BenchTable fallback_table;
  std::string fallback_error;
  CHECK(tinto::ParseBenchTable(fallback_text, fallback_table, fallback_error));
  const auto selection = tinto::Lookup(fallback_table, Hw(16, 4096, "cuda"));
  CHECK(selection.transcription.pick >= 0);
  if (selection.transcription.pick >= 0)
    CHECK_EQ(fallback_table.candidates[selection.transcription.pick].device, std::string("cpu"));
  CHECK(std::any_of(gpu_warnings.begin(), gpu_warnings.end(), [](const auto& w) { return w.find("GPU table unavailable") != std::string::npos; }));
  both.device = "cpu";
  Build(both);
  // No probe runs, no clip, no engine version, unknown reference machine.
  TableConfig no_probe = Config();
  no_probe.machines[0].records.erase(no_probe.machines[0].records.end() - 3, no_probe.machines[0].records.end());
  CHECK(!BuildError(no_probe).empty());
  TableConfig no_clip = Config();
  no_clip.clip.sha256.clear();
  CHECK(BuildError(no_clip).find("clip") != std::string::npos);
  TableConfig no_engine = Config();
  no_engine.engine_version.clear();
  CHECK(BuildError(no_engine).find("engine") != std::string::npos);
  TableConfig no_ref = Config();
  no_ref.reference_machine = "m-zzzzzzzzzzzz";
  CHECK(BuildError(no_ref).find("reference machine") != std::string::npos);
  // A model that lacks a deciding condition is omitted with a warning, not published.
  TableConfig partial = Config();
  partial.machines[0].records.erase(partial.machines[0].records.begin() + 2);  // small loses snr0-pr
  std::vector<std::string> warnings;
  tinto::BenchTable table;
  std::string error;
  CHECK(tinto::ParseBenchTable(Build(partial, &warnings), table, error));
  CHECK(Find(table, "ggml-small-q5_1") == nullptr);
  CHECK(std::any_of(warnings.begin(), warnings.end(), [](const std::string& w) { return w.find("incomplete") != std::string::npos; }));
}

void TestValidator() {
  const std::string good = Build(Config());
  json doc = json::parse(good);
  auto validate = [](const json& d) { return ValidateBenchTable(d.dump()); };
  CHECK(validate(doc).ok());
  json bad = doc;
  bad["candidates"][0]["sha256"] = "XYZ";
  const Validation v = validate(bad);
  CHECK(!v.ok());
  if (!v.errors.empty()) CHECK(v.errors[0].find("sha256") != std::string::npos);
  json dup = doc;
  dup["candidates"][1]["id"] = dup["candidates"][0]["id"];
  CHECK(!validate(dup).ok());
  json no_clip = doc;
  no_clip["probe"].erase("clip_sha256");
  CHECK(!validate(no_clip).ok());
  json zero = doc;
  zero["candidates"][0]["reference_rtf"] = 0;
  CHECK(!validate(zero).ok());
  json gpu = doc;  // a gpu candidate with only cpu probe numbers can not be calibrated
  gpu["candidates"][0]["device"] = "gpu";
  const Validation g = validate(gpu);
  CHECK(g.ok());
  CHECK(std::any_of(g.warnings.begin(), g.warnings.end(), [](const std::string& w) { return w.find("no gpu entry") != std::string::npos; }));
  json with_url = doc;
  with_url["probe"]["clip_url"] = "https://example.org/clip.wav";
  const Validation u = validate(with_url);
  CHECK(std::none_of(u.warnings.begin(), u.warnings.end(), [](const std::string& w) { return w.find("clip_url") != std::string::npos; }));
  CHECK(!ValidateBenchTable("{not json").ok());
}

void TestLicenceLookup() {
  const std::string tsv = "corpus\tlicence_source_url\tlicence\tstatus\nslr61\turl\tCC-BY-SA-4.0\tverified\nbangor\turl\tGPL\tunverified\n";
  std::string licence, error;
  CHECK(LicenceFromTsv(tsv, "slr61", &licence, &error));
  CHECK_EQ(licence, std::string("CC-BY-SA-4.0"));
  CHECK(!LicenceFromTsv(tsv, "bangor", &licence, &error));
  CHECK(error.find("not verified") != std::string::npos);
  CHECK(!LicenceFromTsv(tsv, "nope", &licence, &error));
}

// Hand-built gpu candidates flow through the generator and the lookup separates three machines.
void TestLookupWithGpuCandidates() {
  TableConfig c = Config();
  c.machines[0].records.clear();
  auto add = [&](const std::string& id, std::int64_t size, const std::string& sha, double wer, double rtf, double ram,
                 const std::string& accel, double vram) {
    c.machines[0].records.push_back(P(Rec(id + "-d", "whisper.cpp/ggml-" + id, size, sha, "D", "clean-pr", "public", wer, rtf, ram, accel,
                                          "2026-12-19T05:00:00Z", vram)));
    c.machines[0].records.push_back(P(Rec(id + "-c", "whisper.cpp/ggml-" + id, size, sha, "C", "snr10-pr", "public", wer, rtf, ram, accel,
                                          "2026-12-19T05:00:00Z", vram)));
  };
  add("base-q5_1", 59707625, kShaProbe, 0.30, 0.05, 300, "cpu", 0);
  c.machines[0].records.push_back(P(Rec("gpu-probe-d", "whisper.cpp/ggml-base-q5_1", 59707625, kShaProbe, "D", "clean-pr", "public", 0.30, 0.03, 300, "cuda", "2026-12-19T05:00:00Z", 500)));
  c.machines[0].records.push_back(P(Rec("gpu-probe-c", "whisper.cpp/ggml-base-q5_1", 59707625, kShaProbe, "C", "snr10-pr", "public", 0.30, 0.03, 300, "cuda", "2026-12-19T05:00:00Z", 500)));
  add("small-q5_1", 190085487, kShaSmall, 0.10, 0.40, 700, "cpu", 0);
  add("large-v3-turbo-q5_0", 574041195, kShaBig, 0.08, 0.05, 1500, "cuda", 3000);
  tinto::BenchTable table;
  std::string error;
  CHECK(tinto::ParseBenchTable(Build(c), table, error));
  // 4 GB RAM, no GPU: the gpu candidate never fits, small is the only finalist (base is 3x worse).
  CHECK_EQ(PickId(table, Hw(4, 0, "cpu")), std::string("ggml-small-q5_1"));
  // 8 GB with 4 GB VRAM: 3000 MB VRAM is within 80% of 4096, so the gpu model fits and is best.
  CHECK_EQ(PickId(table, Hw(8, 4096, "cuda")), std::string("ggml-large-v3-turbo-q5_0"));
  // 8 GB with 3 GB VRAM: 3000 MB exceeds 80% of 3072, falls back to small.
  CHECK_EQ(PickId(table, Hw(8, 3072, "cuda")), std::string("ggml-small-q5_1"));
  // 32 GB with 24 GB VRAM: gpu model fits and wins.
  CHECK_EQ(PickId(table, Hw(32, 24576, "cuda")), std::string("ggml-large-v3-turbo-q5_0"));
}

// The committed table was generated from the real T16 runs; it must stay valid and drive the lookup.
void TestRealTable(const std::string& path) {
  std::string text;
  CHECK(ReadFile(path, &text));
  const Validation v = ValidateBenchTable(text);
  for (const auto& e : v.errors) std::cerr << "real table error: " << e << "\n";
  CHECK(v.ok());
  tinto::BenchTable table;
  std::string error;
  CHECK(tinto::ParseBenchTable(text, table, error));
  const json doc = json::parse(text);
  // Final table: tier B exists, so it is not provisional; the whole variant decides and two models are excluded on purpose.
  CHECK(!doc["provisional"].get<bool>());
  CHECK_EQ(doc["deciding_label"].get<std::string>(), std::string("tiers B+C"));
  CHECK_EQ(doc["selection_variant"].get<std::string>(), std::string("whole"));
  CHECK_EQ(doc["excluded_models"].size(), std::size_t(2));
  CHECK(Find(table, "ggml-large-v3") == nullptr);
  CHECK(Find(table, "ggml-large-v3-q5_0") == nullptr);
  CHECK_EQ(table.probe.id, std::string("ggml-base-q5_1"));
  CHECK_EQ(table.probe.clip_sha256.size(), std::size_t(64));
  CHECK_EQ(table.probe.clip_license, std::string("CC-BY-SA-4.0"));
  CHECK(!table.probe.clip_id.empty());
  CHECK(!table.probe.rtf.empty());
  // The hash and size of every file come from the verified weights manifest, not from the records.
  const auto* medium = Find(table, "ggml-medium-q5_0");
  CHECK(medium != nullptr);
  if (medium) {
    CHECK_EQ(medium->file_size_bytes, std::int64_t(539212467));
    CHECK_EQ(medium->engine, std::string("whisper.cpp"));
    CHECK_EQ(medium->quantization, std::string("q5_0"));
  }
  // Finalists per synthetic machine. Every measured candidate ran on the CPU, so a GPU adds nothing
  // yet; the 1 GB machine can not hold medium (1270 MB peak > 80% of 1024) and falls back to small.
  struct Case { const char* name; tinto::Profile hw; std::vector<std::string> finalists; };
  const std::vector<Case> cases = {
      {"4 GB RAM, cpu only", Hw(4, 0, "cpu"), {"ggml-medium-q5_0"}},
      {"8 GB RAM, 4 GB VRAM gpu", Hw(8, 4096, "cuda"), {"ggml-medium-q5_0"}},
      {"32 GB RAM, 24 GB VRAM gpu", Hw(32, 24576, "cuda"), {"ggml-medium-q5_0"}},
      {"1 GB RAM, cpu only", Hw(1, 0, "cpu"), {"ggml-small-q5_1"}},
  };
  for (const auto& c : cases) {
    const auto sel = tinto::Lookup(table, c.hw);
    std::vector<std::string> ids;
    for (auto i : sel.transcription.finalists) ids.push_back(table.candidates[i].id);
    if (ids != c.finalists) std::cerr << "finalists differ for " << c.name << "\n";
    CHECK(ids == c.finalists);
    CHECK_EQ(sel.transcription.pick >= 0 ? table.candidates[sel.transcription.pick].id : std::string("none"), c.finalists[0]);
    // No eligible diarization candidate in the table: the built-in default decides (T17).
    CHECK_EQ(sel.diarization.pick, -1);
  }
  CHECK_EQ(tinto::Lookup(table, Hw(0, 0, "cpu")).transcription.pick, -1);
}

std::string Slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

// Writes a results folder the CLI can read and compares its output with the library's.
void TestCommandLine(const std::string& exe) {
  const fs::path root = fs::temp_directory_path() / "tinto-bench-table-gen-test";
  fs::remove_all(root);
  const TableConfig config = Config();
  const fs::path runs = root / "results" / config.machines[0].key / "runs";
  fs::create_directories(runs);
  json machine = {{"machine_key", config.machines[0].key},
                  {"hardware", {{"cpu", "test cpu"}, {"threads", 8}, {"ram_gb", 16}, {"gpu", ""}, {"accel", "cpu"}, {"vram_mb", 0}}}};
  std::ofstream(root / "results" / config.machines[0].key / "machine.json") << machine.dump();
  // Rebuild the same records as run files.
  struct Spec { const char *id, *model, *sha, *tier, *cond, *kind; std::int64_t size; double wer, rtf, ram; const char* started; };
  const Spec specs[] = {
      {"r01", "whisper.cpp/ggml-small-q5_1", "a", "D", "clean-pr", "public", 190085487, 0.10, 0.4, 500, "2026-12-19T05:00:00Z"},
      {"r02", "whisper.cpp/ggml-small-q5_1", "a", "C", "snr10-pr", "public", 190085487, 0.15, 0.6, 600, "2026-12-19T05:00:00Z"},
      {"r03", "whisper.cpp/ggml-small-q5_1", "a", "C", "snr0-pr", "public", 190085487, 0.25, 0.6, 610, "2026-12-19T05:00:00Z"},
      {"r04", "whisper.cpp/ggml-small-q5_1", "a", "A", "real", "silver", 190085487, 0.90, 5.0, 900, "2026-12-19T05:00:00Z"},
      {"r05", "whisper.cpp/ggml-large-v3-turbo-q5_0", "b", "D", "clean-pr", "public", 574041195, 0.08, 0.8, 1500, "2026-12-19T06:00:00Z"},
      {"r06", "whisper.cpp/ggml-large-v3-turbo-q5_0", "b", "C", "snr10-pr", "public", 574041195, 0.12, 0.9, 1600, "2026-12-19T05:00:00Z"},
      {"r07", "whisper.cpp/ggml-large-v3-turbo-q5_0", "b", "C", "snr0-pr", "public", 574041195, 0.16, 0.9, 1700, "2026-12-19T05:00:00Z"},
      {"r08", "whisper.cpp/ggml-base-q5_1", "c", "D", "clean-pr", "public", 59707625, 0.30, 0.04, 300, "2026-12-19T05:00:00Z"},
      {"r09", "whisper.cpp/ggml-base-q5_1", "c", "C", "snr10-pr", "public", 59707625, 0.30, 0.06, 300, "2026-12-19T05:00:00Z"},
      {"r10", "whisper.cpp/ggml-base-q5_1", "c", "C", "snr0-pr", "public", 59707625, 0.30, 0.06, 300, "2026-12-19T05:00:00Z"}};
  for (const auto& s : specs) {
    std::ofstream(runs / (std::string(s.id) + ".json"))
        << Rec(s.id, s.model, s.size, std::string(64, s.sha[0]), s.tier, s.cond, s.kind, s.wer, s.rtf, s.ram, "cpu", s.started);
  }
  std::ofstream(root / "manifest.json") << kManifest;
  std::ofstream(root / "catalog.tsv") << "id\ttask\truntime\tweights\teligibility\treason\n"
      "whisper.cpp/ggml-small-q5_1\ttranscribe\twhisper.cpp\twhisper.cpp/ggml-small-q5_1.bin\teligible\t\n"
      "whisper.cpp/ggml-large-v3-turbo-q5_0\ttranscribe\twhisper.cpp\twhisper.cpp/ggml-large-v3-turbo-q5_0.bin\teligible\t\n"
      "whisper.cpp/ggml-base-q5_1\ttranscribe\twhisper.cpp\twhisper.cpp/ggml-base-q5_1.bin\teligible\t\n"
      "nemo/canary-1b-v2\ttranscribe\tnemo\t\tnot-eligible\tno ONNX export\n"
      "cohere/transcribe\ttranscribe\ttransformers\t\tnot-eligible\tgated\n";
  std::ofstream(root / "diarization.tsv") << "sherpa-onnx-baseline\teligible\tonnx\tMIT\tbaseline\n"
      "pyannote-community-1\tnot-eligible\tbin\tsee manifest\tPyTorch weights only\n";
  std::ofstream(root / "licences.tsv") << "corpus\turl\tlicence\tstatus\nslr61\tu\tCC-BY-SA-4.0\tverified\n";
  // A clip whose hash the test computes itself.
  std::ofstream(root / "clip.wav", std::ios::binary) << "RIFFtest";
  const std::string clip_hash = Sha256FileHex((root / "clip.wav").string());
  CHECK_EQ(clip_hash.size(), std::size_t(64));

  const std::string out = (root / "table.json").string();
  const std::string cmd = "\"" + exe + "\" generate --results-dir \"" + (root / "results").string() +
                          "\" --reference-machine " + config.machines[0].key + " --catalog \"" + (root / "catalog.tsv").string() +
                          "\" --diarize-catalog \"" + (root / "diarization.tsv").string() + "\" --weights-manifest \"" +
                          (root / "manifest.json").string() + "\" --clip-file \"" + (root / "clip.wav").string() +
                          "\" --clip-id clip-1 --clip-corpus slr61 --licences-tsv \"" + (root / "licences.tsv").string() +
                          "\" --engine-version deadbeef --out \"" + out + "\" 2> \"" + (root / "stderr.txt").string() + "\"";
  CHECK_EQ(ShellRun(cmd), 0);
  const std::string produced = Slurp(out);
  CHECK(!produced.empty());
  const json doc = json::parse(produced);
  CHECK_EQ(doc["probe"]["clip_sha256"].get<std::string>(), clip_hash);
  CHECK_EQ(doc["probe"]["clip_license"].get<std::string>(), std::string("CC-BY-SA-4.0"));
  CHECK_EQ(doc["candidates"].size(), std::size_t(6));  // three measured, two listed-only transcription, one diarization
  // Same inputs a second time: byte-identical file.
  const std::string out2 = (root / "table2.json").string();
  std::string cmd2 = cmd;
  cmd2.replace(cmd2.find(out), out.size(), out2);
  CHECK_EQ(ShellRun(cmd2), 0);
  CHECK_EQ(produced, Slurp(out2));
  // validate: warnings alone pass, --werror fails, a broken file fails.
  const std::string validate = "\"" + exe + "\" validate \"" + out + "\" > \"" + (root / "v.txt").string() + "\"";
  CHECK_EQ(ShellRun(validate), 0);
  CHECK(Slurp(root / "v.txt").find("VALID") != std::string::npos);
  const std::string strict = "\"" + exe + "\" validate \"" + out + "\" --werror > \"" + (root / "v2.txt").string() + "\"";
  CHECK(ShellRun(strict) != 0);
  std::ofstream(root / "broken.json") << "{\"schema_version\": 1}";
  const std::string broken = "\"" + exe + "\" validate \"" + (root / "broken.json").string() + "\" > \"" + (root / "v3.txt").string() + "\"";
  CHECK(ShellRun(broken) != 0);
  CHECK(Slurp(root / "v3.txt").find("INVALID") != std::string::npos);
  // CRLF line endings (a Windows checkout of the TSV files) read the same as LF.
  std::ofstream(root / "licences.tsv", std::ios::binary)
      << "corpus\turl\tlicence\tstatus\r\nslr61\tu\tCC-BY-SA-4.0\tverified\r\n";
  std::ofstream(root / "diarization.tsv", std::ios::binary)
      << "sherpa-onnx-baseline\teligible\tonnx\tMIT\tbaseline\r\n"
         "pyannote-community-1\tnot-eligible\tbin\tsee manifest\tPyTorch weights only\r\n";
  CHECK_EQ(ShellRun(cmd), 0);
  CHECK_EQ(Slurp(out), produced);
  // CLI wiring of the rerun rule and the variant filter: a rerun of small on tier D (RTF 0.2 instead of 0.4) replaces
  // the older run, and a split-variant record with an absurd WER and RTF must not reach the whole-variant table.
  {
    auto tagged = [&](const std::string& text, const std::map<std::string, std::string>& extra) {
      json record = json::parse(text);
      for (const auto& kv : extra) record["inputs"]["settings"][kv.first] = kv.second;
      return record.dump();
    };
    std::ofstream(runs / "r11.json") << tagged(Rec("r11", "whisper.cpp/ggml-small-q5_1", 190085487, std::string(64, 'a'), "D",
                                                  "clean-pr", "public", 0.10, 0.2, 500, "cpu", "2026-12-19T05:30:00Z"),
                                               {{"tag.rerun", "idle"}});
    std::ofstream(runs / "r12.json") << tagged(Rec("r12", "whisper.cpp/ggml-small-q5_1", 190085487, std::string(64, 'a'), "D",
                                                  "clean-pr", "public", 0.90, 9.0, 500, "cpu", "2026-12-19T05:40:00Z"),
                                               {{"tag.variant", "split"}});
    const std::string out3 = (root / "table3.json").string();
    std::string cmd3 = cmd;
    cmd3.replace(cmd3.find(out), out.size(), out3);
    CHECK_EQ(ShellRun(cmd3), 0);
    const json t3 = json::parse(Slurp(out3));
    double rtf = -1, wer = -1;
    for (const auto& c : t3["candidates"]) {
      if (c["id"] == "ggml-small-q5_1") { rtf = c["reference_rtf"].get<double>(); wer = c["wer"].get<double>(); }
    }
    CHECK(rtf > 0.39 && rtf < 0.41);  // (0.2 rerun + 0.6) / 2, not (0.4 + 0.6) / 2 and not the split run
    CHECK(wer < 0.2);
    CHECK_EQ(t3["selection_variant"].get<std::string>(), std::string("whole"));
  // --exclude-model: the model leaves the pick and the candidates, and the table states why, with its tiers and pooled WER.
  {
    const std::string out4 = (root / "table4.json").string();
    std::string cmd4 = cmd;
    cmd4.replace(cmd4.find(out), out.size(), out4);
    cmd4 += " --exclude-model whisper.cpp/ggml-large-v3-turbo-q5_0=dominated-in-test";
    CHECK_EQ(ShellRun(cmd4), 0);
    const json t4 = json::parse(Slurp(out4));
    for (const auto& c : t4["candidates"]) CHECK(c["id"] != "ggml-large-v3-turbo-q5_0");
    CHECK_EQ(t4["excluded_models"].size(), std::size_t(1));
    CHECK_EQ(t4["excluded_models"][0]["reason"].get<std::string>(), std::string("dominated-in-test"));
    CHECK_EQ(t4["excluded_models"][0]["tiers"].dump(), std::string("[\"C\",\"D\"]"));
    CHECK(t4["excluded_models"][0]["pooled_wer"].get<double>() > 0.1);
    CHECK(t3["excluded_models"].empty());  // no exclusion given: nothing is listed
    CHECK(ShellRun(cmd4 + " --exclude-model noreason") != 0);
  }
  }
  // A licence that is not verified is refused.
  std::ofstream(root / "licences.tsv") << "corpus\turl\tlicence\tstatus\nslr61\tu\tCC-BY-SA-4.0\tunverified\n";
  CHECK(ShellRun(cmd) != 0);
  fs::remove_all(root);
}

}  // namespace

int main(int argc, char** argv) {
  TestGenerate();
  TestDeterminism();
  TestRefusals();
  TestValidator();
  TestLicenceLookup();
  TestLookupWithGpuCandidates();
  if (argc > 1) TestRealTable(argv[1]);
  if (argc > 2) TestCommandLine(argv[2]);
  TEST_MAIN_END();
}

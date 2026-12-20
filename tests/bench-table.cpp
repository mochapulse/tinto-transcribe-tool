// bench-table.json parser/validator and the hardware lookup (plan T17, T20).
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

#include "json.hpp"
#include "tinto/bench_table.hpp"
#include "tinto/config.hpp"
#include "tinto/paths.hpp"
#include "tinto/profile.hpp"

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

using json = nlohmann::json;
const std::string kHash(64, 'a');

json Candidate(const std::string& id, const char* kind, const char* device, double error,
               double ram_mb, double vram_mb, double rtf, std::int64_t size) {
  return {{"id", id},
          {"kind", kind},
          {"eligible", true},
          {"variant", "v"},
          {"model_version", "1"},
          {"quantization", "q5"},
          {"engine", "whisper.cpp"},
          {"engine_version", "1.7"},
          {"license", "MIT"},
          {"device", device},
          {"file_size_bytes", size},
          {"sha256", kHash},
          {std::string(std::string(kind) == "transcription" ? "wer" : "der"), error},
          {"peak_ram_mb", ram_mb},
          {"peak_vram_mb", vram_mb},
          {"reference_rtf", rtf}};
}

json BaseTable() {
  return {{"schema_version", 1},
          {"generated", "2026-12-18T00:00:00Z"},
          {"tinto_version", "0.0.0"},
          {"probe",
           {{"id", "ggml-base-q5_1"},
            {"sha256", kHash},
            {"file_size_bytes", 59707625},
            {"clip_id", "clip"},
            {"clip_license", "CC0"},
            {"clip_sha256", kHash},
            {"rtf", json::array({{{"machine_key", "m-1"}, {"device", "cpu"}, {"rtf", 0.2}}})}}},
          {"candidates", json::array()}};
}

bool Parse(const json& doc, tinto::BenchTable& table, std::string& error) {
  return tinto::ParseBenchTable(doc.dump(), table, error);
}

tinto::Profile Hardware(int ram_gb, int vram_mb, const char* accel, int cores) {
  tinto::Profile p;
  p.ram_gb = ram_gb;
  p.vram_mb = vram_mb;
  p.accel = accel;
  p.gpu_backend_available = p.accel != "cpu";
  p.cores_physical = cores;
  return p;
}

std::string PickId(const tinto::BenchTable& t, const tinto::StageSelection& s) {
  return s.pick < 0 ? "" : t.candidates[s.pick].id;
}

}  // namespace

int main() {
  using tinto::BenchTable;

  {
    auto gpu = Candidate("gpu", "transcription", "gpu", 0.1, 1, 100, 0.1, 1);
    json only = BaseTable();
    only["candidates"].push_back(gpu);
    BenchTable parsed;
    std::string error;
    Check(Parse(only, parsed, error), "GPU fixture parses");
    tinto::Profile unavailable;
    unavailable.ram_gb = 8;
    unavailable.vram_mb = 4096;
    unavailable.accel = "cuda";
    Check(!tinto::FitsHardware(parsed.candidates[0], unavailable), "GPU requires verified backend");
    unavailable.gpu_backend_available = true;
    Check(tinto::FitsHardware(parsed.candidates[0], unavailable), "verified GPU backend can fit");
  }

  // A table with three transcription candidates and two diarization candidates.
  json doc = BaseTable();
  auto& list = doc["candidates"];
  //                  id          kind             dev    err   ram   vram  rtf  size
  list.push_back(Candidate("big-gpu", "transcription", "gpu", 0.10, 3000, 3500, 0.05, 900));
  list.push_back(Candidate("mid-cpu", "transcription", "cpu", 0.102, 6000, 0, 0.60, 600));
  list.push_back(Candidate("small-cpu", "transcription", "cpu", 0.20, 1200, 0, 0.30, 200));
  list.push_back(Candidate("huge-cpu", "transcription", "cpu", 0.08, 40000, 0, 2.0, 3000));
  list.push_back(Candidate("diar-a", "diarization", "cpu", 0.15, 800, 0, 0.1, 50));
  list.push_back(Candidate("diar-b", "diarization", "cpu", 0.153, 700, 0, 0.1, 40));
  json ineligible = {{"id", "no-onnx"}, {"kind", "transcription"}, {"eligible", false},
                     {"not_eligible_reason", "no ggml or ONNX export"}};
  list.push_back(ineligible);

  BenchTable table;
  std::string error;
  Check(Parse(doc, table, error), "valid table parses: " + error);
  Check(table.candidates.size() == 7, "all candidates kept, including the ineligible one");
  Check(table.probe.rtf.size() == 1 && table.probe.rtf[0].machine_key == "m-1", "probe RTF read");

  // GPU 4 GB (3.2 GB usable VRAM would exclude the 3500 MB model: 80% of 4096 = 3276).
  {
    const auto sel = tinto::Lookup(table, Hardware(16, 4096, "cuda", 4));
    Check(sel.transcription.pick < 0 || PickId(table, sel.transcription) != "big-gpu",
          "fit gate: 3500 MB peak VRAM does not fit 80% of 4096 MB");
    // Without big-gpu: mid-cpu (0.102) is the best that fits (huge-cpu 40 GB RAM does not).
    Check(PickId(table, sel.transcription) == "mid-cpu", "GPU 4 GB pick is mid-cpu, got " +
                                                              PickId(table, sel.transcription));
    Check(PickId(table, sel.diarization) == "diar-b",
          "diarization: within 5% of 0.15 the smaller/faster-tie diar-b wins");
  }
  // GPU 8 GB: big-gpu fits and has the best error among fitting models; fastest within 5%.
  {
    const auto sel = tinto::Lookup(table, Hardware(16, 8192, "cuda", 4));
    Check(PickId(table, sel.transcription) == "big-gpu", "GPU 8 GB pick is big-gpu");
    Check(sel.transcription.finalists.size() == 2, "finalists: big-gpu and mid-cpu within 5%");
  }
  // CPU 8 cores 16 GB: gpu model never fits; mid-cpu is within 5% of... best fitting is mid-cpu.
  {
    const auto sel = tinto::Lookup(table, Hardware(16, 0, "cpu", 8));
    Check(PickId(table, sel.transcription) == "mid-cpu", "CPU 16 GB pick is mid-cpu");
  }
  // Small CPU 4 GB: mid-cpu needs 6000 MB > 80% of 4096; small-cpu fits.
  {
    const auto sel = tinto::Lookup(table, Hardware(4, 0, "cpu", 2));
    Check(PickId(table, sel.transcription) == "small-cpu", "small CPU 4 GB pick is small-cpu");
    Check(sel.transcription.finalists.size() == 1, "one finalist when only one fits");
  }
  // Fit gate excludes an oversized model even when it has the best error rate.
  {
    const auto sel = tinto::Lookup(table, Hardware(16, 0, "cpu", 8));
    for (auto i : sel.transcription.finalists) {
      Check(table.candidates[i].id != "huge-cpu", "oversized model is not a finalist");
    }
  }
  // Nothing fits: no pick, no crash.
  {
    const auto sel = tinto::Lookup(table, Hardware(1, 0, "cpu", 2));
    Check(sel.transcription.pick < 0, "no pick when nothing fits");
  }
  // Ineligible candidates are never picked or finalists.
  {
    const auto sel = tinto::Lookup(table, Hardware(64, 0, "cpu", 16));
    Check(PickId(table, sel.transcription) == "huge-cpu", "big machine picks the best model");
    for (auto i : sel.transcription.finalists) Check(table.candidates[i].eligible, "eligible only");
  }
  // The 5% relative tolerance is pinned at its edges: best 0.10, so 0.1049 and
  // 0.105 are finalists and 0.1051 is not (0.04 or 0.10 would change the set).
  {
    json edge = BaseTable();
    edge["candidates"].push_back(Candidate("best", "transcription", "cpu", 0.10, 100, 0, 1.0, 500));
    edge["candidates"].push_back(Candidate("in-a", "transcription", "cpu", 0.1049, 100, 0, 0.9, 500));
    edge["candidates"].push_back(Candidate("on-edge", "transcription", "cpu", 0.105, 100, 0, 0.8, 500));
    edge["candidates"].push_back(Candidate("out", "transcription", "cpu", 0.1051, 100, 0, 0.1, 500));
    BenchTable t;
    Check(Parse(edge, t, error), "edge table parses");
    const auto sel = tinto::Lookup(t, Hardware(8, 0, "cpu", 4)).transcription;
    std::set<std::string> ids;
    for (auto i : sel.finalists) ids.insert(t.candidates[i].id);
    Check(ids == std::set<std::string>({"best", "in-a", "on-edge"}),
          "finalists are exactly best, 0.1049 and 0.105");
    Check(PickId(t, sel) == "on-edge", "fastest finalist wins; 0.1051 is too far even if faster");
  }
  // Ties on error rate and RTF go to the smaller model.
  {
    json tie = BaseTable();
    tie["candidates"].push_back(Candidate("fat", "transcription", "cpu", 0.1, 100, 0, 0.5, 900));
    tie["candidates"].push_back(Candidate("lean", "transcription", "cpu", 0.1, 100, 0, 0.5, 100));
    BenchTable t;
    Check(Parse(tie, t, error), "tie table parses");
    Check(PickId(t, tinto::Lookup(t, Hardware(8, 0, "cpu", 4)).transcription) == "lean",
          "ties go to the smaller model");
  }

  // Built-in default table: one model per stage per machine.
  Check(tinto::BuiltinDefaultPick(Hardware(16, 4096, "cuda", 4)).transcription == "large-v3-turbo",
        "built-in: GPU -> turbo");
  Check(tinto::BuiltinDefaultPick(Hardware(16, 0, "cpu", 8)).transcription == "large-v3-turbo",
        "built-in: CPU >= 8 cores -> turbo");
  Check(tinto::BuiltinDefaultPick(Hardware(8, 0, "cpu", 4)).transcription == "small",
        "built-in: CPU 4 cores -> small");
  Check(tinto::BuiltinDefaultPick(Hardware(2, 0, "cpu", 8)).transcription == "base",
        "built-in: under 3 GB RAM -> base");
  Check(tinto::BuiltinDefaultPick(Hardware(8, 0, "cpu", 4)).diarization ==
            tinto::kBuiltinDiarizationModel,
        "built-in: one diarization model");

  // Schema validation rejects malformed input.
  {
    BenchTable t;
    Check(!tinto::ParseBenchTable("not json", t, error) && !error.empty(), "rejects non-JSON");
    Check(!tinto::ParseBenchTable("[]", t, error), "rejects a non-object");
    json with_url = BaseTable();
    Check(Parse(with_url, t, error) && t.probe.clip_url.empty(), "clip_url is optional");
    with_url["probe"]["clip_url"] = "https://example.test/clip.wav";
    Check(Parse(with_url, t, error) && t.probe.clip_url == "https://example.test/clip.wav",
          "clip_url is read");
    with_url["probe"]["clip_url"] = "http://example.test/clip.wav";
    Check(!Parse(with_url, t, error) && error.find("clip_url") != std::string::npos,
          "a non-https clip_url is rejected: " + error);
    json bad = BaseTable();
    bad["schema_version"] = 3;
    Check(!Parse(bad, t, error) && error.find("schema_version") != std::string::npos,
          "rejects an unknown schema version: " + error);
    json v2 = BaseTable();
    v2["schema_version"] = 2;
    v2["candidates"].push_back(Candidate("x", "transcription", "cpu", 0.1, 1, 0, 1, 1));
    v2["candidates"].push_back(Candidate("x", "transcription", "gpu", 0.1, 1, 1, 1, 1));
    Check(Parse(v2, t, error) && t.schema_version == 2 && t.candidates.size() == 2,
          "v2 accepts distinct devices for one model: " + error);
    auto inconsistent = v2;
    inconsistent["candidates"][1]["sha256"] = std::string(64, 'b');
    Check(!Parse(inconsistent, t, error) && error.find("identity") != std::string::npos,
          "v2 rejects inconsistent model weights: " + error);
    inconsistent = v2;
    inconsistent["candidates"][1]["kind"] = "diarization";
    inconsistent["candidates"][1]["der"] = 0.1;
    Check(!Parse(inconsistent, t, error) && error.find("identity") != std::string::npos,
          "v2 rejects inconsistent model kinds: " + error);
    v2["candidates"].push_back(v2["candidates"][0]);
    Check(!Parse(v2, t, error) && error.find("duplicate") != std::string::npos,
          "v2 rejects duplicate model/device pair: " + error);
    v2["candidates"].erase(2);
    v2["schema_version"] = 1;
    Check(!Parse(v2, t, error) && error.find("duplicate") != std::string::npos,
          "v1 retains unique model IDs: " + error);
    bad = BaseTable();
    bad.erase("probe");
    Check(!Parse(bad, t, error) && error.find("probe") != std::string::npos,
          "rejects a missing probe: " + error);
    bad = BaseTable();
    bad["candidates"].push_back(Candidate("x", "transcription", "cpu", 0.1, 1, 0, 1, 1));
    bad["candidates"][0]["kind"] = "translation";
    Check(!Parse(bad, t, error) && error.find("kind") != std::string::npos,
          "rejects an unknown kind: " + error);
    bad = BaseTable();
    bad["candidates"].push_back(Candidate("x", "transcription", "cpu", 0.1, 1, 0, 1, 1));
    bad["candidates"][0]["sha256"] = "xyz";
    Check(!Parse(bad, t, error) && error.find("sha256") != std::string::npos,
          "rejects a bad sha256: " + error);
    bad = BaseTable();
    bad["candidates"].push_back(Candidate("x", "transcription", "cpu", 0.1, 1, 0, 1, 1));
    bad["candidates"][0]["wer"] = -0.1;
    Check(!Parse(bad, t, error) && error.find("wer") != std::string::npos,
          "rejects a negative error rate: " + error);
    bad = BaseTable();
    bad["candidates"].push_back(Candidate("x", "transcription", "cpu", 0.1, 1, 0, 1, 1));
    bad["candidates"][0].erase("peak_ram_mb");
    Check(!Parse(bad, t, error) && error.find("peak_ram_mb") != std::string::npos,
          "rejects a missing field: " + error);
    bad = BaseTable();
    bad["candidates"].push_back(Candidate("x", "transcription", "tpu", 0.1, 1, 0, 1, 1));
    Check(!Parse(bad, t, error) && error.find("device") != std::string::npos,
          "rejects an unknown device: " + error);
    bad = BaseTable();
    bad["candidates"].push_back(Candidate("x", "transcription", "cpu", 0.1, 1, 0, 1, 1));
    bad["candidates"].push_back(Candidate("x", "diarization", "cpu", 0.1, 1, 0, 1, 1));
    Check(!Parse(bad, t, error) && error.find("duplicate") != std::string::npos,
          "rejects a duplicate id: " + error);
    bad = BaseTable();
    bad["candidates"].push_back(
        {{"id", "n"}, {"kind", "transcription"}, {"eligible", false}});
    Check(!Parse(bad, t, error) && error.find("not_eligible_reason") != std::string::npos,
          "an ineligible entry must say why: " + error);
  }

  // The table path comes from TINTO_BENCH_TABLE when set.
  {
    const auto dir = std::filesystem::temp_directory_path() / "tinto-bench-table-test";
    std::filesystem::create_directories(dir);
    const auto file = dir / "bench-table.json";
    std::ofstream(file) << doc.dump(2);
#ifdef _WIN32
    _putenv_s("TINTO_BENCH_TABLE", file.string().c_str());
#else
    setenv("TINTO_BENCH_TABLE", file.c_str(), 1);
#endif
    Check(tinto::FindBenchTablePath() == file, "TINTO_BENCH_TABLE selects the table");
    BenchTable loaded;
    Check(tinto::LoadBenchTable(file, loaded, error), "table loads from disk: " + error);
    // DetectAndDecide uses the table: the detected machine's pick is a table id
    // or the built-in default, and says which one decided.
    const tinto::Profile p = tinto::DetectAndDecide();
    Check(!p.transcription_model.empty() && !p.diarization_model.empty(),
          "DetectAndDecide fills both models");
    Check(p.decision_source == "bench-table" || p.decision_source == "built-in default table",
          "decision source is recorded");
    std::filesystem::remove_all(dir);
  }

  if (failures == 0) std::cout << "bench-table: all checks passed\n";
  return failures == 0 ? 0 : 1;
}

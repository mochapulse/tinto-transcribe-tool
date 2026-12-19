#pragma once
// bench-table.json generator and validator (plan T20, D9, D11). The generator turns the immutable
// run records (D12) of the reference machine into the distributable table that `tinto init` reads
// (format: docs/bench-table.md, parser: core/include/tinto/bench_table.hpp). Pure functions: the
// same records and inputs always produce byte-identical output; the only clock is the newest run
// start time found in the records.

#include <cstdint>
#include <string>
#include <vector>

#include "bench/catalog.hpp"
#include "bench/report.hpp"
#include "bench/results.hpp"

namespace tinto::bench {

// All parsed runs of one machine (one folder under the results root).
struct MachineData {
  std::string key;
  Hardware hardware;
  std::vector<RunRecord> records;
};

// The calibration clip every machine times the probe on. It is a mono 16 kHz WAV that is never
// committed; the table records its identity and licence.
struct ClipInfo {
  std::string id;
  std::string license;  // SPDX-like identifier, from tools/data/licences.tsv (status verified)
  std::string sha256;
  std::int64_t size_bytes = 0;
  std::string url;      // optional https:// URL; empty until the clip is hosted
};

struct TableConfig {
  std::vector<MachineData> machines;
  std::string reference_machine;  // candidate WER/RAM/RTF come from this machine only
  std::string engine_version;     // pinned whisper.cpp revision used by the benchmark runs
  std::string probe_model = "whisper.cpp/ggml-base-q5_1";  // catalog id of the probe
  std::vector<CatalogEntry> catalog;                       // transcription and diarization entries
  std::string weights_manifest_json;                       // ~/tinto-weights/MANIFEST.json
  ClipInfo clip;
  std::string device;  // "cpu" or "gpu": keep only runs of that device; empty keeps all
  std::string variant = "whole";  // how the audio was fed to the models in the records used ("whole" or "split"); informational
  std::vector<Exclusion> exclusions;  // models left out of the pick on purpose, each with its reason
};

// Builds the table JSON. False with `error` on inconsistent input (a model file whose hash or size
// differs between the records and the manifest, a model measured on two devices without `device`,
// a missing probe, a missing clip). `warnings` receives non-fatal findings (omitted candidates).
bool BuildBenchTableJson(const TableConfig& config, std::string* json_text, std::vector<std::string>* warnings,
                         std::string* error);

struct Validation {
  std::vector<std::string> errors;    // the table is not usable
  std::vector<std::string> warnings;  // usable, but something is missing or provisional
  bool ok() const { return errors.empty(); }
};

// Checks `json_text` against the schema the product reads (ParseBenchTable) plus the gaps a
// parsing success does not show: no clip URL, provisional deciding tiers, a stage without
// candidates, a candidate device without probe RTF entries.
Validation ValidateBenchTable(const std::string& json_text);

// Looks a corpus up in tools/data/licences.tsv text; the licence must have status `verified`.
bool LicenceFromTsv(const std::string& tsv, const std::string& corpus, std::string* licence, std::string* error);

}  // namespace tinto::bench

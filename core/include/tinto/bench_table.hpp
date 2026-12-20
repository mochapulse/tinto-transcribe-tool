#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "tinto/profile.hpp"

// bench-table.json: the distributable result of the model benchmark (plan D9,
// D11, T20). Format: docs/bench-table.md. `tinto init` looks up the pick for the
// detected hardware in it; without a table the built-in default table decides.
namespace tinto {

inline constexpr int kBenchTableSchemaVersion = 1;

// Selection rule constants (plan D9, Q6).
inline constexpr double kFitFraction = 0.8;      // at most 80% of RAM and of VRAM
inline constexpr double kWerTolerance = 0.05;    // 5% relative error rate

// Identifiers of the built-in default table.
inline constexpr const char* kBuiltinDiarizationModel = "sherpa-pyannote-3.0-titanet-small";

enum class CandidateKind { kTranscription, kDiarization };
const char* ToString(CandidateKind kind);

struct BenchCandidate {
  std::string id;
  CandidateKind kind = CandidateKind::kTranscription;
  std::string variant;
  std::string model_version;
  std::string quantization;
  std::string engine;
  std::string engine_version;
  std::string license;
  std::string device;  // "cpu" or "gpu": where peak_vram_mb and reference_rtf were measured
  std::int64_t file_size_bytes = 0;
  std::string sha256;
  double error_rate = 0;  // WER (transcription) or DER (diarization), tier-B/C aggregate
  double peak_ram_mb = 0;
  double peak_vram_mb = 0;
  double reference_rtf = 0;
  bool eligible = true;  // false: listed but never picked (plan D10, Q9)
  std::string not_eligible_reason;
};

struct ProbeRtf {
  std::string machine_key;
  std::string device;  // "cpu" or "gpu"
  double rtf = 0;
};

struct BenchProbe {
  std::string id;
  std::string sha256;
  std::int64_t file_size_bytes = 0;
  std::string clip_id;
  std::string clip_license;
  std::string clip_sha256;
  std::string clip_url;  // optional https:// URL of the calibration clip; empty when absent
  std::vector<ProbeRtf> rtf;
};

struct BenchTable {
  int schema_version = kBenchTableSchemaVersion;
  std::string generated;
  std::string tinto_version;
  BenchProbe probe;
  std::vector<BenchCandidate> candidates;
};

// Parses and validates `text`. On failure returns false and sets `error` to a
// message naming the offending field.
bool ParseBenchTable(const std::string& text, BenchTable& table, std::string& error);

// Reads and parses a file.
bool LoadBenchTable(const std::filesystem::path& path, BenchTable& table, std::string& error);

// Where a table is expected, first existing wins: $TINTO_BENCH_TABLE (tests),
// ~/.tinto/bench-table.json, then next to the executable (bench-table.json or
// ../share/tinto/bench-table.json). Empty when none exists.
std::filesystem::path FindBenchTablePath();

// The finalists of one stage and the pick (indices into BenchTable::candidates).
struct StageSelection {
  std::vector<std::size_t> finalists;  // fit and within tolerance, fastest first
  int pick = -1;                       // finalists.front(), or -1 when nothing fits
};

struct Selection {
  StageSelection transcription;
  StageSelection diarization;
};

// True when `c` fits the machine: peak RAM and peak VRAM at most 80% of the
// profile's RAM and VRAM. A "gpu" candidate never fits a machine without a GPU.
bool FitsHardware(const BenchCandidate& c, const Profile& hw);

// Selection rule per stage: among eligible candidates that fit, the best error
// rate; finalists are those within 5% relative of it; the pick is the fastest
// finalist (reference RTF), ties to the smaller file. There is no RTF gate.
Selection Lookup(const BenchTable& table, const Profile& hw);

// Built-in default table: one transcription and one diarization model per
// machine (the previous GPU / cores / RAM rule). Used when no table exists.
struct DefaultPick {
  std::string transcription;
  std::string diarization;
};
DefaultPick BuiltinDefaultPick(const Profile& hw);

}  // namespace tinto

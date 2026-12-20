#pragma once
// Per-machine results store, fit gate and the model selection rule.
//
// Layout (everything below results_root is written by the harness, never edited):
//   <root>/<machine_key>/machine.json        hardware profile the key was derived from
//   <root>/<machine_key>/runs/<run_id>.json  one immutable file per run (D12)
//   <root>/<machine_key>/latest.json         pointer to the newest run (the only rewritten file)

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "bench/metrics.hpp"
#include "bench/runner.hpp"

namespace tinto::bench {

inline constexpr int kResultsSchemaVersion = 1;
inline constexpr double kFitFraction = 0.8;
inline constexpr double kSelectionTolerance = 0.05;  // 5% relative quality (Q6)

// Mirrors the fields tinto::Profile (core/include/tinto/profile.hpp) records, plus VRAM.
struct Hardware {
  std::string cpu;
  int threads = 0;
  int ram_gb = 0;
  std::string gpu;
  std::string accel;  // "cuda", "rocm" or "cpu"
  int vram_mb = 0;    // total VRAM of the first GPU; 0 when none or unknown
};

// "m-" + 12 hex characters of SHA-256 over the canonical hardware fields.
std::string MachineKey(const Hardware& hardware);

struct FitResult {
  bool ok = true;
  std::string reason;  // empty when ok; otherwise says which budget was exceeded
};

// Fit gate: peak usage must stay within `fraction` of the free budget. A budget whose free
// amount is unknown (<= 0, or VRAM not measured) is not gated.
FitResult FitGate(std::int64_t peak_ram_bytes, std::int64_t free_ram_bytes, bool vram_known,
                  std::int64_t peak_vram_mb, std::int64_t free_vram_mb,
                  double fraction = kFitFraction);

// Pre-load check: the weights alone must fit within the fit fraction of the free memory of the
// device that holds them (VRAM when `uses_gpu`, else RAM). Unknown budgets are not gated.
FitResult WeightsFit(std::int64_t weights_bytes, bool uses_gpu, std::int64_t free_ram_bytes,
                     bool vram_known, std::int64_t free_vram_mb);

struct RunInputs {
  Hardware hardware;
  std::string tinto_version;
  std::string git_commit;
  std::string runner;
  Task task = Task::kTranscribe;
  std::string audio_name;  // file name only; the path is private
  std::string audio_sha256;
  std::string reference_sha256;
  ModelInfo model;
  std::string model_file_sha256;
  std::map<std::string, std::string> settings;
  std::string started_utc;
  std::string finished_utc;
  std::string run_id;
};

struct Reference {
  std::string text;                  // transcription task
  std::vector<SpeakerTurn> turns;    // diarization task
  bool has_turns = true;             // false: no diarization reference, so no DER is computed
};

// Serializes one run (status ok / does-not-fit / error) to pretty JSON.
std::string BuildRunRecordJson(const RunInputs& inputs, const Measurement& measurement,
                               const Reference& reference);

std::string UtcNowIso();       // "2026-12-18T17:58:01Z"
// "<compact UTC time>-<8 hex>"; the hex part hashes `seed` plus a nanosecond clock.
std::string MakeRunId(const std::string& seed);

// Writes machine.json (once), the run file (exclusive: fails if it exists) and latest.json.
bool WriteRun(const std::string& results_root, const Hardware& hardware, const std::string& run_id,
              const std::string& record_json, std::string* run_path, std::string* error);

struct Candidate {
  std::string run_id;
  std::string model_id;
  std::string status;           // "ok", "does-not-fit" or "error"
  double quality = 0;           // WER (transcription) or DER (diarization); lower is better
  double rtf = 0;               // speed, used only to break near-ties
  std::int64_t model_size_bytes = 0;
};

// Extracts a Candidate from a run file's JSON; false when it is malformed.
bool ParseCandidate(const std::string& record_json, Candidate* candidate);
// Loads every run of one task under <results_root>/<machine_key>/runs.
std::vector<Candidate> LoadCandidates(const std::string& results_root, const std::string& machine_key,
                                      Task task);

struct Selection {
  int index = -1;     // index into the candidates passed in; -1 when nothing fits
  std::string rule;   // "none-fit", "only-fitting-candidate", "best-quality",
                      // "fastest-within-tolerance", "tie-smaller-model"
};

// D9/Q6: among candidates with status "ok", the best quality wins; among those within
// `tolerance` relative quality of the best, the fastest (lowest RTF); equal speed goes to the
// smaller model. Candidates that do not fit or failed are never selected.
Selection Select(const std::vector<Candidate>& candidates, double tolerance = kSelectionTolerance);

}  // namespace tinto::bench

#pragma once
// bench-report: aggregates immutable run records (D12) into per-tier tables and applies the
// selection rule (D9, Q6) on the tiers that decide. Pure functions over parsed records; the
// only I/O is LoadRunRecords.

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "bench/results.hpp"

namespace tinto::bench {

// One run file reduced to what the report needs. Tier, condition and reference kind come from the
// `--tag` options the driver passes to bench-run (settings "tag.tier", "tag.condition",
// "tag.reference_kind").
struct RunRecord {
  std::string run_id;
  std::string task;            // "transcribe" or "diarize"
  std::string status;          // "ok", "does-not-fit" or "error"
  std::string model_id;
  std::int64_t size_bytes = 0;
  std::string tier;            // "A", "B", "C" or "D"; empty when untagged
  std::string condition;       // e.g. "real", "clean-pr", "snr10-pr"
  std::string reference_kind;  // "silver" (approximate) or "public"
  std::string accel;           // "cpu" or "gpu"
  double rtf = 0;
  double load_sec = 0;
  double audio_sec = 0;
  double peak_ram_mb = 0;
  std::optional<double> peak_vram_mb;
  std::optional<double> wer;
  std::optional<double> eter;  // English-term error rate
  std::optional<double> der;
  std::optional<int> hypothesis_speakers;
};

bool ParseRunRecord(const std::string& record_json, RunRecord* record);
// Every parsable run under <results_root>/<machine_key>/runs, sorted by file name.
std::vector<RunRecord> LoadRunRecords(const std::string& results_root, const std::string& machine_key);

// One table row: all repeats of one model on one (task, tier, condition).
struct Row {
  std::string task, tier, condition, reference_kind, model_id;
  std::string status;  // "ok", "does-not-fit" or "error" (worst of the repeats)
  int runs = 0;
  std::int64_t size_bytes = 0;
  std::optional<double> wer, eter, der;  // mean over the repeats that have it
  double rtf_median = 0;
  double load_median = 0;
  double peak_ram_mb = 0;                // maximum over the repeats
  std::optional<double> peak_vram_mb;    // maximum over the repeats
  std::optional<int> hypothesis_speakers;  // median over the repeats
};

// Groups records by (task, tier, condition, model). Untagged records (no tier) are rejected by
// setting `error`; the order is task, tier, condition, model id.
bool AggregateRows(const std::vector<RunRecord>& records, std::vector<Row>* rows, std::string* error);

// Which tiers decide the pick: B and C when tier B exists, otherwise D and C (provisional). Tier A
// (silver) never decides. Only tiers in `available` are returned.
struct Deciding {
  std::vector<std::string> tiers;
  bool provisional = false;  // true when tier B is missing
  std::string label;         // "tiers B+C" or "provisional: tiers D+C (tier B not available)"
};
Deciding DecidingTiers(const std::set<std::string>& available);

struct PooledModel {
  std::string model_id;
  std::string status;                   // "ok", "does-not-fit", "error" or "incomplete"
  double quality = 0;                   // mean over the deciding tiers of the tier mean WER
  double rtf = 0;                       // mean over the deciding tiers of the tier mean RTF
  std::int64_t size_bytes = 0;
  std::map<std::string, double> tier_quality;  // per deciding tier, for the report
};

// Pools rows of ONE task over `tiers` for the selection. Each tier counts equally (mean of the
// per-condition values); tiers are never merged into one pile of utterances. Refused (false with
// `error`) when a tier is silver or unknown to the rows, has mixed reference kinds, or when
// `tiers` is empty. A model missing a (tier, condition) that another model has is "incomplete".
bool PoolForSelection(const std::vector<Row>& rows, const std::string& task,
                      const std::vector<std::string>& tiers, std::vector<PooledModel>* pooled,
                      std::string* error);

// Applies Select (Q6) to the pooled models; index refers to `pooled`, -1 when none fits.
Selection SelectPooled(const std::vector<PooledModel>& pooled, double tolerance = kSelectionTolerance);

// Diarization has one eligible candidate and no DER reference in the tiers available: the pick is
// decided by fit, then speed (RTF median on tier A), ties to the smaller model. `index` refers to
// the diarize rows passed in.
Selection SelectDiarization(const std::vector<Row>& diarize_rows);

// Renders the full human report body (tables, picks, labels) as Markdown. `not_eligible` lists
// candidates that were never run, with their reason ("id: reason").
std::string RenderMarkdown(const std::vector<Row>& rows, const Hardware& hardware,
                           const std::vector<std::string>& not_eligible);

}  // namespace tinto::bench

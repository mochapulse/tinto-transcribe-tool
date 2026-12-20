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
  std::string variant;         // "whole" (default) or e.g. "split": how the audio was fed to the model (tag.variant)
  std::string rerun;           // non-empty when this run supersedes older runs of the same cell (tag.rerun)
  std::string accel;           // "cpu" or "gpu"
  std::vector<std::pair<std::int64_t, int>> gpu_utilization;  // -1 means missing
  double rtf = 0;
  double load_sec = 0;
  double audio_sec = 0;
  double peak_ram_mb = 0;
  std::optional<double> peak_vram_mb;
  std::optional<double> wer;
  std::optional<double> eter;  // English-term error rate
  std::optional<double> der;
  std::optional<int> hypothesis_speakers;
  // Traceability (D12). Hashes are full SHA-256 hex; the report prints a 12-character prefix.
  std::string audio_name, audio_sha256, model_sha256, reference_sha256, settings_hash;
  std::string git_commit, started_utc, error;
  std::string tinto_version;  // version of the tinto build that produced the run (tool.tinto_version)
  std::string output_text;  // transcript; used offline for agreement, never printed
};

bool ParseRunRecord(const std::string& record_json, RunRecord* record);
// Records of one variant; a record without a variant tag belongs to "whole".
std::vector<RunRecord> SelectVariant(const std::vector<RunRecord>& records, const std::string& variant);
// Rerun rule: when a (task, tier, condition, model, variant, accelerator) cell has at least one record tagged `rerun`, only the
// tagged records stay and the older untagged ones are dropped from the tables, the selection and the table export.
// The immutable records are never deleted; the dropped run ids are returned in `superseded`.
std::vector<RunRecord> ApplyRerunPrecedence(const std::vector<RunRecord>& records, std::vector<std::string>* superseded);
// Every parsable run under <results_root>/<machine_key>/runs, sorted by file name.
std::vector<RunRecord> LoadRunRecords(const std::string& results_root, const std::string& machine_key);

// One table row: all repeats of one model on one (task, tier, condition).
struct Row {
  std::string task, tier, condition, reference_kind, model_id;
  std::string status;  // "ok", "does-not-fit" or "error" (worst of the repeats)
  std::string accel;   // accelerator the engine used ("cpu" or "gpu"); "mixed" when repeats differ
  int runs = 0;
  std::int64_t size_bytes = 0;
  std::optional<double> wer, eter, der;  // mean over the repeats that have it
  double rtf_median = 0;
  double load_median = 0;
  double peak_ram_mb = 0;                // maximum over the repeats
  std::optional<double> peak_vram_mb;    // maximum over the repeats
  std::optional<int> hypothesis_speakers;  // median over the repeats
  double audio_sec = 0;
  std::vector<std::string> run_ids;        // every immutable run behind this row
};

// Groups records by (task, tier, condition, model). Untagged records (no tier) are rejected by
// setting `error`; the order is task, tier, condition, model id.
bool AggregateRows(const std::vector<RunRecord>& records, std::vector<Row>* rows, std::string* error);

// Early elimination (maintainer decision): a model can be left out of the pick and of the exported table, but only
// explicitly and with a reason. The incomplete-model rule is untouched: any model that is not listed and lacks a
// condition is still refused. `--exclude-model ID=reason` on the command lines.
struct Exclusion {
  std::string model_id;
  std::string reason;
};
// Parses "ID=reason"; both parts must be non-empty.
bool ParseExclusion(const std::string& arg, Exclusion* exclusion);
// What the report and the table state about an excluded model: the non-silver tiers it was measured on and its pooled
// WER there (mean over those tiers of the tier mean), or nullopt when it has no ok run with a WER.
struct ExclusionInfo {
  std::string model_id, reason;
  std::vector<std::string> tiers;
  std::optional<double> pooled_wer;
  int runs = 0;  // recorded runs of the model in `rows`
};
std::vector<ExclusionInfo> DescribeExclusions(const std::vector<Row>& rows, const std::vector<Exclusion>& exclusions);
// Rows without the excluded models (what the selection pools).
std::vector<Row> WithoutExcluded(const std::vector<Row>& rows, const std::vector<Exclusion>& exclusions);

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

// Pairwise agreement on one tier (D8): entry [x][y] is the WER of model x measured against model y
// as if y were the reference, on the first ok run of each model. `vs_silver[x]` is x against the silver
// reference text when its SHA-256 equals the records' reference_sha256. Agreement, not accuracy.
struct Agreement {
  std::vector<std::string> models;
  std::vector<std::vector<double>> wer;
  std::vector<std::optional<double>> vs_silver;
  std::string audio_name;
};
bool ComputeAgreement(const std::vector<RunRecord>& records, const std::string& tier,
                      const std::string& silver_text, Agreement* agreement, std::string* error);
std::string RenderAgreement(const Agreement& agreement, const std::string& tier);

// Run index: one line per immutable run with its IDs and hashes (no transcript text).
std::string RenderRunIndex(const std::vector<RunRecord>& records);
// Chronological log of every recorded run, failures and does-not-fit included, plus attempts the
// driver logged as failed without a record (`unrecorded`, free text lines).
std::string RenderRunLog(const std::vector<RunRecord>& records, const std::vector<std::string>& unrecorded);

// Renders the full human report body (tables, picks, labels) as Markdown. `not_eligible` lists
// candidates that were never run, with their reason ("id: reason").
std::string RenderMarkdown(const std::vector<Row>& rows, const Hardware& hardware,
                           const std::vector<std::string>& not_eligible,
                           const std::vector<Exclusion>& exclusions = {});

}  // namespace tinto::bench

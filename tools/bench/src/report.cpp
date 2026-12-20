#include "bench/report.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <sstream>
#include <tuple>

#include "bench/metrics.hpp"
#include "bench/sha256.hpp"
#include "bench/text.hpp"
#include "json.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace tinto::bench {
namespace {

std::optional<double> OptNumber(const json& object, const char* key) {
  if (!object.is_object() || !object.contains(key) || !object[key].is_number()) return std::nullopt;
  return object[key].get<double>();
}

double Median(std::vector<double> values) {
  if (values.empty()) return 0;
  std::sort(values.begin(), values.end());
  const std::size_t n = values.size();
  return n % 2 ? values[n / 2] : (values[n / 2 - 1] + values[n / 2]) / 2.0;
}

std::optional<double> Mean(const std::vector<double>& values) {
  if (values.empty()) return std::nullopt;
  double sum = 0;
  for (double v : values) sum += v;
  return sum / static_cast<double>(values.size());
}

std::string Fixed(double v, int digits) {
  char buffer[64];
  std::snprintf(buffer, sizeof buffer, "%.*f", digits, v);
  return buffer;
}

std::string Pct(const std::optional<double>& v) { return v ? Fixed(*v * 100.0, 2) + "%" : "-"; }
std::string Num(const std::optional<double>& v, int digits) { return v ? Fixed(*v, digits) : "-"; }

std::string JoinIds(const std::vector<std::string>& ids) {
  std::string out;
  for (const auto& id : ids) out += (out.empty() ? "" : ", ") + id;
  return out;
}

int StatusRank(const std::string& s) { return s == "does-not-fit" ? 3 : s == "error" ? 2 : s == "incomplete" ? 1 : 0; }

}  // namespace

bool ParseRunRecord(const std::string& text, RunRecord* r) {
  const json record = json::parse(text, nullptr, false);
  if (record.is_discarded() || !record.is_object()) return false;
  try {
    r->run_id = record.at("run_id").get<std::string>();
    r->task = record.at("task").get<std::string>();
    r->status = record.at("status").get<std::string>();
    const json& model = record.at("inputs").at("model");
    r->model_id = model.at("id").get<std::string>();
    r->size_bytes = model.at("size_bytes").get<std::int64_t>();
    const json& settings = record.at("inputs").at("settings");
    auto setting = [&](const char* key) {
      return settings.contains(key) && settings[key].is_string() ? settings[key].get<std::string>() : std::string();
    };
    r->tier = setting("tag.tier");
    r->condition = setting("tag.condition");
    r->reference_kind = setting("tag.reference_kind");
    r->variant = setting("tag.variant");
    if (r->variant.empty()) r->variant = "whole";
    r->rerun = setting("tag.rerun");
    r->accel = setting("accel_used");
    const json& m = record.at("metrics");
    r->audio_name = record.at("inputs").value("audio_name", "");
    r->audio_sha256 = record.at("inputs").value("audio_sha256", "");
    r->reference_sha256 = record.at("inputs").value("reference_sha256", "");
    r->model_sha256 = model.value("file_sha256", "");
    r->settings_hash = Sha256Hex(settings.dump());
    r->git_commit = record.contains("tool") ? record["tool"].value("git_commit", "") : "";
    r->tinto_version = record.contains("tool") ? record["tool"].value("tinto_version", "") : "";
    r->started_utc = record.contains("timestamps") ? record["timestamps"].value("started_utc", "") : "";
    r->error = record.contains("error") && record["error"].is_string() ? record["error"].get<std::string>() : "";
    if (record.contains("output") && record["output"].is_object() && record["output"].contains("text") &&
        record["output"]["text"].is_string()) {
      r->output_text = record["output"]["text"].get<std::string>();
    }
    r->gpu_utilization.clear();
    if (m.contains("gpu_utilization") && m["gpu_utilization"].is_array()) {
      for (const auto& sample : m["gpu_utilization"]) {
        if (!sample.is_object() || !sample.contains("elapsed_ms") || !sample["elapsed_ms"].is_number_integer() ||
            !sample.contains("percent") || (!sample["percent"].is_null() && !sample["percent"].is_number_integer())) {
          r->gpu_utilization.emplace_back(-1, -1);
          continue;
        }
        r->gpu_utilization.emplace_back(sample["elapsed_ms"].get<std::int64_t>(),
            sample["percent"].is_null() ? -1 : sample["percent"].get<int>());
      }
    }
    r->rtf = OptNumber(m, "rtf").value_or(0);
    r->load_sec = OptNumber(m, "load_sec").value_or(0);
    r->audio_sec = OptNumber(m, "audio_sec").value_or(0);
    r->peak_ram_mb = OptNumber(m, "peak_ram_mb").value_or(0);
    r->peak_vram_mb = OptNumber(m, "peak_vram_mb");
    r->wer = OptNumber(m, "wer");
    r->eter = OptNumber(m, "english_term_error_rate");
    r->der = OptNumber(m, "der");
    if (const auto speakers = OptNumber(m, "hypothesis_speakers")) r->hypothesis_speakers = static_cast<int>(*speakers);
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

std::vector<RunRecord> LoadRunRecords(const std::string& results_root, const std::string& machine_key) {
  std::vector<RunRecord> out;
  const fs::path runs = fs::path(results_root) / machine_key / "runs";
  if (!fs::is_directory(runs)) return out;
  std::vector<fs::path> files;
  for (const auto& entry : fs::directory_iterator(runs)) {
    if (entry.path().extension() == ".json") files.push_back(entry.path());
  }
  std::sort(files.begin(), files.end());
  for (const auto& file : files) {
    std::string text;
    RunRecord record;
    if (ReadFile(file.string(), &text) && ParseRunRecord(text, &record)) out.push_back(record);
  }
  return out;
}

std::vector<RunRecord> SelectVariant(const std::vector<RunRecord>& records, const std::string& variant) {
  std::vector<RunRecord> out;
  for (const auto& r : records) if (r.variant == variant) out.push_back(r);
  return out;
}

std::vector<RunRecord> ApplyRerunPrecedence(const std::vector<RunRecord>& records, std::vector<std::string>* superseded) {
  using Key = std::tuple<std::string, std::string, std::string, std::string, std::string, std::string>;
  std::set<Key> rerun_cells;
  auto key = [](const RunRecord& r) { return Key{r.task, r.tier, r.condition, r.model_id, r.variant, r.accel}; };
  for (const auto& r : records) if (!r.rerun.empty()) rerun_cells.insert(key(r));
  std::vector<RunRecord> out;
  if (superseded) superseded->clear();
  for (const auto& r : records) {
    if (r.rerun.empty() && rerun_cells.count(key(r))) {
      if (superseded) superseded->push_back(r.run_id);
      continue;
    }
    out.push_back(r);
  }
  return out;
}

bool AggregateRows(const std::vector<RunRecord>& records, std::vector<Row>* rows, std::string* error) {
  std::map<std::tuple<std::string, std::string, std::string, std::string>, std::vector<const RunRecord*>> groups;
  for (const auto& r : records) {
    if (r.tier.empty()) {
      if (error) *error = "run " + r.run_id + " has no tier tag; it cannot be placed in a table";
      return false;
    }
    groups[{r.task, r.tier, r.condition, r.model_id}].push_back(&r);
  }
  rows->clear();
  for (const auto& [key, runs] : groups) {
    Row row;
    std::tie(row.task, row.tier, row.condition, row.model_id) = key;
    row.runs = static_cast<int>(runs.size());
    row.status = "ok";
    std::vector<double> rtf, load, wer, eter, der, speakers;
    std::set<std::string> accels;
    std::set<std::string> kinds;
    for (const RunRecord* r : runs) {
      accels.insert(r->accel);
      if (r->status == "does-not-fit") row.status = "does-not-fit";
      else if (r->status == "error" && row.status != "does-not-fit") row.status = "error";
      row.size_bytes = std::max(row.size_bytes, r->size_bytes);
      kinds.insert(r->reference_kind);
      row.run_ids.push_back(r->run_id);
      row.audio_sec = std::max(row.audio_sec, r->audio_sec);
      rtf.push_back(r->rtf);
      load.push_back(r->load_sec);
      row.peak_ram_mb = std::max(row.peak_ram_mb, r->peak_ram_mb);
      if (r->peak_vram_mb) row.peak_vram_mb = std::max(row.peak_vram_mb.value_or(0), *r->peak_vram_mb);
      if (r->wer) wer.push_back(*r->wer);
      if (r->eter) eter.push_back(*r->eter);
      if (r->der) der.push_back(*r->der);
      if (r->hypothesis_speakers) speakers.push_back(*r->hypothesis_speakers);
    }
    for (const auto& a : accels) row.accel += (row.accel.empty() ? "" : "+") + a;
    // Reference kinds never mix inside one row; a row with two kinds is flagged by joining them.
    for (const auto& k : kinds) row.reference_kind += (row.reference_kind.empty() ? "" : "+") + k;
    row.rtf_median = Median(rtf);
    row.load_median = Median(load);
    row.wer = Mean(wer);
    row.eter = Mean(eter);
    row.der = Mean(der);
    if (!speakers.empty()) row.hypothesis_speakers = static_cast<int>(std::lround(Median(speakers)));
    rows->push_back(row);
  }
  return true;
}

Deciding DecidingTiers(const std::set<std::string>& available) {
  Deciding d;
  const bool has_b = available.count("B") > 0;
  const std::string lead = has_b ? "B" : "D";
  if (available.count(lead)) d.tiers.push_back(lead);
  if (available.count("C")) d.tiers.push_back("C");
  d.provisional = !has_b;
  std::string names;
  for (const auto& t : d.tiers) names += (names.empty() ? "" : "+") + t;
  if (d.tiers.empty()) d.label = "no deciding tier available";
  else d.label = has_b ? (d.tiers.size() > 1 ? "tiers " : "tier ") + names : "provisional: tiers " + names + " (tier B not available)";
  return d;
}

bool PoolForSelection(const std::vector<Row>& rows, const std::string& task,
                      const std::vector<std::string>& tiers, std::vector<PooledModel>* pooled,
                      std::string* error) {
  auto fail = [&](const std::string& message) {
    if (error) *error = message;
    return false;
  };
  if (tiers.empty()) return fail("no deciding tier given");
  std::map<std::string, PooledModel> models;
  std::map<std::string, std::map<std::string, std::vector<double>>> wer_of, rtf_of;  // model -> tier -> per condition
  std::map<std::string, std::set<std::string>> seen;                                  // model -> "tier|condition"
  std::set<std::string> expected;                                                     // "tier|condition"
  for (const std::string& tier : tiers) {
    std::set<std::string> kinds;
    bool any = false;
    for (const Row& row : rows) {
      if (row.task != task || row.tier != tier) continue;
      any = true;
      kinds.insert(row.reference_kind);
      if (row.reference_kind.find("silver") != std::string::npos) {
        return fail("tier " + tier + " has a silver (approximate) reference; it never decides a pick");
      }
      expected.insert(tier + "|" + row.condition);
      PooledModel& model = models[row.model_id];
      model.model_id = row.model_id;
      model.size_bytes = std::max(model.size_bytes, row.size_bytes);
      if (StatusRank(row.status) > StatusRank(model.status)) model.status = row.status;
      seen[row.model_id].insert(tier + "|" + row.condition);
      if (row.status == "ok" && row.wer) {
        wer_of[row.model_id][tier].push_back(*row.wer);
        rtf_of[row.model_id][tier].push_back(row.rtf_median);
      }
    }
    if (!any) return fail("tier " + tier + " has no " + task + " records");
    if (kinds.size() > 1) return fail("tier " + tier + " mixes reference kinds");
  }
  pooled->clear();
  for (auto& [id, model] : models) {
    if (model.status.empty()) model.status = "ok";
    if (model.status == "ok" && seen[id].size() != expected.size()) model.status = "incomplete";
    if (model.status == "ok") {
      double q = 0, r = 0;
      for (const std::string& tier : tiers) {
        const double tq = *Mean(wer_of[id][tier]);
        model.tier_quality[tier] = tq;
        q += tq;
        r += *Mean(rtf_of[id][tier]);
      }
      model.quality = q / static_cast<double>(tiers.size());
      model.rtf = r / static_cast<double>(tiers.size());
    }
    pooled->push_back(model);
  }
  return true;
}

Selection SelectPooled(const std::vector<PooledModel>& pooled, double tolerance) {
  std::vector<Candidate> candidates;
  for (const auto& p : pooled) {
    Candidate c;
    c.run_id = p.model_id;
    c.model_id = p.model_id;
    c.status = p.status;
    c.quality = p.quality;
    c.rtf = p.rtf;
    c.model_size_bytes = p.size_bytes;
    candidates.push_back(c);
  }
  return Select(candidates, tolerance);
}

Selection SelectDiarization(const std::vector<Row>& rows) {
  std::vector<Candidate> candidates;
  for (const auto& r : rows) {
    Candidate c;
    c.run_id = c.model_id = r.model_id;
    c.status = r.status;
    c.quality = 0;  // no DER reference: every candidate that fits is equal on quality
    c.rtf = r.rtf_median;
    c.model_size_bytes = r.size_bytes;
    candidates.push_back(c);
  }
  return Select(candidates);
}

bool ParseExclusion(const std::string& arg, Exclusion* exclusion) {
  const std::size_t eq = arg.find('=');
  if (eq == std::string::npos || eq == 0 || eq + 1 >= arg.size()) return false;
  exclusion->model_id = arg.substr(0, eq);
  exclusion->reason = arg.substr(eq + 1);
  return true;
}

namespace {
bool IsExcluded(const std::string& model_id, const std::vector<Exclusion>& exclusions) {
  for (const auto& e : exclusions) if (e.model_id == model_id) return true;
  return false;
}
}  // namespace

std::vector<ExclusionInfo> DescribeExclusions(const std::vector<Row>& rows, const std::vector<Exclusion>& exclusions) {
  std::vector<ExclusionInfo> out;
  for (const auto& e : exclusions) {
    ExclusionInfo info;
    info.model_id = e.model_id;
    info.reason = e.reason;
    std::map<std::string, std::vector<double>> by_tier;  // tier -> WER of each ok condition
    for (const Row& row : rows) {
      if (row.task != "transcribe" || row.model_id != e.model_id) continue;
      info.runs += row.runs;
      if (row.status != "ok" || !row.wer || row.reference_kind.find("silver") != std::string::npos) continue;
      by_tier[row.tier].push_back(*row.wer);
    }
    std::vector<double> tier_means;
    for (const auto& [tier, wers] : by_tier) {
      info.tiers.push_back(tier);
      tier_means.push_back(Mean(wers).value_or(0));
    }
    if (!tier_means.empty()) info.pooled_wer = Mean(tier_means);
    out.push_back(info);
  }
  return out;
}

std::vector<Row> WithoutExcluded(const std::vector<Row>& rows, const std::vector<Exclusion>& exclusions) {
  std::vector<Row> out;
  for (const Row& row : rows) if (!IsExcluded(row.model_id, exclusions)) out.push_back(row);
  return out;
}

std::string RenderMarkdown(const std::vector<Row>& rows, const Hardware& hw,
                           const std::vector<std::string>& not_eligible, const std::vector<Exclusion>& exclusions) {
  std::ostringstream out;
  out << "### Machine\n\n- CPU: " << hw.cpu << " (" << hw.threads << " threads), RAM " << hw.ram_gb
      << " GB\n- GPU: ";
  if (!hw.gpu.empty()) out << hw.gpu;
  else if (hw.vram_mb > 0) out << "present, name not detected";
  else out << "none";
  out << ", VRAM " << hw.vram_mb << " MB; accelerator detected by tinto init: " << hw.accel << "\n";
  {
    std::set<std::string> used;
    for (const Row& row : rows) if (!row.accel.empty()) used.insert(row.accel);
    std::string joined;
    for (const auto& a : used) joined += (joined.empty() ? "" : ", ") + a;
    out << "- Accelerator actually used by the benchmark runs: " << (joined.empty() ? "unknown" : joined) << "\n";
    if (!joined.empty() && joined == "cpu" && !hw.accel.empty() && hw.accel != "cpu") {
      out << "- The GPU was detected but not used: the engine in these runs is a CPU-only build, so the VRAM "
             "column is not a GPU measurement.\n";
    }
    out << "\n";
  }


  std::set<std::string> task_tiers[2];
  for (const Row& row : rows) task_tiers[row.task == "diarize" ? 1 : 0].insert(row.tier);

  for (const std::string task : {"transcribe", "diarize"}) {
    std::vector<std::string> tiers(task_tiers[task == "diarize"].begin(), task_tiers[task == "diarize"].end());
    if (tiers.empty()) continue;
    out << "## " << (task == "transcribe" ? "Transcription" : "Diarization") << " results\n\n";
    for (const std::string& tier : tiers) {
      std::string kind;
      for (const Row& row : rows) if (row.task == task && row.tier == tier) { kind = row.reference_kind; break; }
      out << "### Tier " << tier << " (" << (kind.find("silver") != std::string::npos ? "silver reference, WER is approximate"
                                              : "public reference") << ")\n\n";
      out << "| Model | Condition | Runs | Status | " << (task == "transcribe" ? "WER | English-term error |" : "Speakers found |")
          << " RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |\n";
      out << "|---|---|---|---|" << (task == "transcribe" ? "---|---|" : "---|") << "---|---|---|---|---|---|\n";
      for (const Row& row : rows) {
        if (row.task != task || row.tier != tier) continue;
        out << "| " << row.model_id << (IsExcluded(row.model_id, exclusions) ? " (excluded)" : "") << " | " << row.condition << " | " << row.runs << " | " << row.status << " | ";
        if (task == "transcribe") out << Pct(row.wer) << " | " << Pct(row.eter) << " | ";
        else out << (row.hypothesis_speakers ? std::to_string(*row.hypothesis_speakers) : "-") << " | ";
        out << (row.status == "does-not-fit" ? std::string("-") : Fixed(row.rtf_median, 3)) << " | "
            << (row.status == "does-not-fit" ? std::string("-") : Fixed(row.peak_ram_mb, 0)) << " | "
            << Num(row.peak_vram_mb, 0) << " | " << (row.status == "does-not-fit" ? std::string("-") : Fixed(row.load_median, 2))
            << " | " << Fixed(static_cast<double>(row.size_bytes) / (1024.0 * 1024.0), 0) << " | " << JoinIds(row.run_ids) << " |\n";
      }
      if (task == "diarize") {
        for (const Row& row : rows) {
          if (row.task != task || row.tier != tier) continue;
          out << "- " << row.model_id << ": over the full " << Fixed(row.audio_sec, 1) << " s of audio (" << row.runs
              << " run(s)) it output " << (row.hypothesis_speakers ? std::to_string(*row.hypothesis_speakers) : "?")
              << " speakers; median RTF " << Fixed(row.rtf_median, 3) << ", peak RAM " << Fixed(row.peak_ram_mb, 0)
              << " MB. No speaker-turn reference exists, so this is speed, memory and speaker count only, not accuracy.\n";
        }
        out << "\n";
      }
      out << "\n";
    }
  }

  out << "## Selection\n\nRule (D9, Q6): among models that fit, the best WER; then the fastest among those within 5% "
         "relative WER of the best; ties go to the smaller model. No RTF gate.\n\n";
  {
    const std::vector<Row> pick_rows = WithoutExcluded(rows, exclusions);
    std::set<std::string> available;
    for (const Row& row : pick_rows) if (row.task == "transcribe" && row.reference_kind.find("silver") == std::string::npos) available.insert(row.tier);
    const Deciding deciding = DecidingTiers(available);
    out << "### Transcription pick (" << deciding.label << ")\n\n";
    std::vector<PooledModel> pooled;
    std::string error;
    if (deciding.tiers.empty() || !PoolForSelection(pick_rows, "transcribe", deciding.tiers, &pooled, &error)) {
      out << "No pick: " << (deciding.tiers.empty() ? "no deciding tier has data" : error) << ".\n\n";
    } else {
      const Selection selection = SelectPooled(pooled);
      out << "| Model | Status | Pooled WER |";
      for (const auto& t : deciding.tiers) out << " WER tier " << t << " |";
      out << " Pooled RTF | Size MB |\n|---|---|---|";
      for (std::size_t i = 0; i < deciding.tiers.size(); ++i) out << "---|";
      out << "---|---|\n";
      for (std::size_t i = 0; i < pooled.size(); ++i) {
        const PooledModel& p = pooled[i];
        const bool ok = p.status == "ok";
        out << "| " << p.model_id << (static_cast<int>(i) == selection.index ? " **(pick)**" : "") << " | " << p.status
            << " | " << (ok ? Pct(p.quality) : "-") << " |";
        for (const auto& t : deciding.tiers) out << " " << (ok ? Pct(p.tier_quality.at(t)) : "-") << " |";
        out << " " << (ok ? Fixed(p.rtf, 3) : "-") << " | " << Fixed(static_cast<double>(p.size_bytes) / (1024.0 * 1024.0), 0) << " |\n";
      }
      out << "\n";
      if (selection.index >= 0) {
        out << "Pick: **" << pooled[selection.index].model_id << "**, chosen by rule `" << selection.rule << "`, decided on "
            << deciding.label << ".\n\n";
      } else {
        out << "Pick: none, no candidate fits (`" << selection.rule << "`).\n\n";
      }
    }
  }
  if (!exclusions.empty()) {
    out << "### Excluded models (early elimination)\n\n"
           "These models are left out of the pick on purpose. The reason is the maintainer's; the numbers are what the "
           "records show on the tiers they were measured on (their rows stay in the tier tables, marked excluded). Any other "
           "model that lacks a condition is still refused as incomplete.\n\n"
           "| Model | Reason | Tiers measured | Pooled WER there | Runs |\n|---|---|---|---|---|\n";
    for (const ExclusionInfo& info : DescribeExclusions(rows, exclusions)) {
      std::string tiers;
      for (const auto& t : info.tiers) tiers += (tiers.empty() ? "" : "+") + t;
      out << "| " << info.model_id << " | " << info.reason << " | " << (tiers.empty() ? "none" : tiers) << " | "
          << (info.pooled_wer ? Pct(info.pooled_wer) : "-") << " | " << info.runs << " |\n";
    }
    out << "\n";
  }
  {
    std::vector<Row> diarize;
    for (const Row& row : rows) if (row.task == "diarize") diarize.push_back(row);
    if (!diarize.empty()) {
      out << "### Diarization pick\n\n";
      const Selection selection = SelectDiarization(diarize);
      if (selection.index >= 0) {
        out << "Pick: **" << diarize[selection.index].model_id << "**, rule `" << selection.rule
            << "`. Only one candidate is eligible (D10, Q9) and no tier has a speaker-turn reference, so DER was not "
               "measured: the pick rests on fit and speed alone.\n\n";
      } else {
        out << "Pick: none, no diarization candidate fits.\n\n";
      }
    }
  }
  if (!not_eligible.empty()) {
    out << "## Candidates not run (not-eligible, D10/Q9)\n\n";
    for (const auto& line : not_eligible) out << "- " << line << "\n";
    out << "\n";
  }
  return out.str();
}


bool ComputeAgreement(const std::vector<RunRecord>& records, const std::string& tier,
                      const std::string& silver_text, Agreement* agreement, std::string* error) {
  std::map<std::string, const RunRecord*> first;  // first ok transcription run of each model on the tier
  for (const RunRecord& r : records) {
    if (r.task != "transcribe" || r.tier != tier || r.status != "ok" || r.output_text.empty()) continue;
    auto it = first.find(r.model_id);
    if (it == first.end() || r.run_id < it->second->run_id) first[r.model_id] = &r;
  }
  if (first.empty()) {
    if (error) *error = "no ok transcription runs on tier " + tier;
    return false;
  }
  const std::string audio_sha = first.begin()->second->audio_sha256;
  for (const auto& kv : first) {
    if (kv.second->audio_sha256 != audio_sha) {
      if (error) *error = "tier " + tier + " holds more than one audio; agreement needs a single recording";
      return false;
    }
  }
  agreement->audio_name = first.begin()->second->audio_name;
  agreement->models.clear();
  for (const auto& kv : first) agreement->models.push_back(kv.first);
  const std::size_t n = agreement->models.size();
  agreement->wer.assign(n, std::vector<double>(n, 0.0));
  agreement->vs_silver.assign(n, std::nullopt);
  const bool silver_ok = !silver_text.empty() && Sha256Hex(silver_text) == first.begin()->second->reference_sha256;
  for (std::size_t x = 0; x < n; ++x) {
    const std::string& hyp = first[agreement->models[x]]->output_text;
    for (std::size_t y = 0; y < n; ++y) {
      agreement->wer[x][y] = x == y ? 0.0 : Wer(first[agreement->models[y]]->output_text, hyp);
    }
    if (silver_ok) agreement->vs_silver[x] = Wer(silver_text, hyp);
  }
  if (!silver_text.empty() && !silver_ok && error) *error = "silver reference text does not match the recorded reference hash";
  return true;
}

std::string RenderAgreement(const Agreement& a, const std::string& tier) {
  std::ostringstream out;
  out << "## Cross-model agreement on tier " << tier << "\n\n"
      << "Computed offline from the transcripts already recorded (no extra runs). Cell (row X, column Y) is the WER of "
         "model X measured with model Y's transcript as the reference. This is **agreement, not accuracy**: the last "
         "column compares each model with the approximate silver reference (D8), whose own error rate is unknown.\n\n"
      << "| Hypothesis \\ Reference |";
  for (const auto& m : a.models) out << " " << m << " |";
  out << " silver reference |\n|---|";
  for (std::size_t i = 0; i <= a.models.size(); ++i) out << "---|";
  out << "\n";
  for (std::size_t x = 0; x < a.models.size(); ++x) {
    out << "| " << a.models[x] << " |";
    for (std::size_t y = 0; y < a.models.size(); ++y) out << " " << (x == y ? std::string("-") : Pct(a.wer[x][y])) << " |";
    out << " " << Pct(a.vs_silver[x]) << " |\n";
  }
  out << "\n";
  return out.str();
}

std::string RenderRunIndex(const std::vector<RunRecord>& records) {
  std::vector<const RunRecord*> sorted;
  for (const auto& r : records) sorted.push_back(&r);
  std::sort(sorted.begin(), sorted.end(), [](const RunRecord* a, const RunRecord* b) {
    return std::tie(a->tier, a->condition, a->task, a->model_id, a->run_id) <
           std::tie(b->tier, b->condition, b->task, b->model_id, b->run_id);
  });
  auto h = [](const std::string& s) { return s.empty() ? std::string("-") : s.substr(0, 12); };
  std::ostringstream out;
  out << "## Run index\n\nEvery run behind the tables above. Records are immutable and stay git-ignored; hashes are "
         "SHA-256 prefixes (12 characters), the settings hash covers the run's recorded settings.\n\n"
      << "| Run ID | Task | Tier | Condition | Model | Status | Audio SHA-256 | Model file SHA-256 | Settings hash | tinto commit | Started (UTC) |\n"
      << "|---|---|---|---|---|---|---|---|---|---|---|\n";
  for (const RunRecord* r : sorted) {
    out << "| " << r->run_id << " | " << r->task << " | " << r->tier << " | " << r->condition << " | " << r->model_id
        << " | " << r->status << " | " << h(r->audio_sha256) << " | " << h(r->model_sha256) << " | " << h(r->settings_hash)
        << " | " << h(r->git_commit) << " | " << r->started_utc << " |\n";
  }
  out << "\n";
  return out.str();
}

std::string RenderRunLog(const std::vector<RunRecord>& records, const std::vector<std::string>& unrecorded) {
  std::vector<const RunRecord*> sorted;
  for (const auto& r : records) sorted.push_back(&r);
  std::sort(sorted.begin(), sorted.end(), [](const RunRecord* a, const RunRecord* b) {
    return std::tie(a->started_utc, a->run_id) < std::tie(b->started_utc, b->run_id);
  });
  std::ostringstream out;
  out << "## Run log (chronological)\n\nEvery recorded attempt, including failures and models that do not fit.\n\n"
      << "| Started (UTC) | Run ID | Task | Tier | Condition | Model | Status | Detail |\n|---|---|---|---|---|---|---|---|\n";
  for (const RunRecord* r : sorted) {
    std::string detail = r->error;
    for (char& c : detail) if (c == '|' || c == '\n') c = ' ';
    out << "| " << r->started_utc << " | " << r->run_id << " | " << r->task << " | " << r->tier << " | " << r->condition
        << " | " << r->model_id << " | " << r->status << " | " << detail << " |\n";
  }
  out << "\n";
  if (unrecorded.empty()) {
    out << "Attempts that produced no record: none.\n\n";
  } else {
    out << "Attempts that produced no record (driver log):\n\n";
    for (const auto& line : unrecorded) out << "- " << line << "\n";
    out << "\n";
  }
  return out.str();
}

}  // namespace tinto::bench

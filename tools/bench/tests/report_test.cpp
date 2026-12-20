// bench-report: aggregation, deciding tiers and the selection rule on hand-built records.
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "bench/report.hpp"
#include "bench/sha256.hpp"
#include "check.hpp"
#include "json.hpp"

using namespace tinto::bench;
using nlohmann::json;

namespace {

constexpr std::int64_t kMb = 1024 * 1024;

std::string Rec(const std::string& id, const std::string& model, std::int64_t size_mb, const std::string& tier,
                const std::string& condition, const std::string& kind, const std::string& status, double wer,
                double rtf, const std::string& task = "transcribe") {
  json metrics = {{"rtf", rtf}, {"load_sec", 1.5}, {"audio_sec", 100.0}, {"peak_ram_mb", 500.0},
                  {"peak_vram_mb", nullptr}};
  if (status == "ok" && task == "transcribe") {
    metrics["wer"] = wer;
    metrics["english_term_error_rate"] = nullptr;
  }
  if (status == "ok" && task == "diarize") metrics["hypothesis_speakers"] = 3;
  json record = {{"run_id", id}, {"task", task}, {"status", status},
                 {"inputs", {{"model", {{"id", model}, {"size_bytes", size_mb * kMb}}},
                             {"settings", {{"tag.tier", tier}, {"tag.condition", condition},
                                           {"tag.reference_kind", kind}, {"accel_used", "cpu"}}}}},
                 {"metrics", metrics}};
  return record.dump();
}

RunRecord P(const std::string& text) {
  RunRecord r;
  CHECK(ParseRunRecord(text, &r));
  return r;
}

std::vector<Row> Rows(const std::vector<RunRecord>& records) {
  std::vector<Row> rows;
  std::string error;
  CHECK(AggregateRows(records, &rows, &error));
  return rows;
}

void TestParseAndAggregate() {
  const RunRecord one = P(Rec("r1", "m/a", 100, "A", "real", "silver", "ok", 0.2, 1.0));
  CHECK_EQ(one.tier, std::string("A"));
  CHECK_EQ(one.reference_kind, std::string("silver"));
  CHECK(!one.peak_vram_mb.has_value());
  RunRecord bad;
  CHECK(!ParseRunRecord("{not json", &bad));

  // Three repeats: median RTF, mean WER, one row.
  const auto rows = Rows({P(Rec("r1", "m/a", 100, "A", "real", "silver", "ok", 0.20, 1.0)),
                          P(Rec("r2", "m/a", 100, "A", "real", "silver", "ok", 0.20, 3.0)),
                          P(Rec("r3", "m/a", 100, "A", "real", "silver", "ok", 0.20, 2.0))});
  CHECK_EQ(rows.size(), std::size_t(1));
  CHECK_EQ(rows[0].runs, 3);
  CHECK_NEAR(rows[0].rtf_median, 2.0, 1e-9);
  CHECK_NEAR(*rows[0].wer, 0.20, 1e-9);

  // Tiers and conditions are never merged: same model on A and D gives two rows.
  const auto split = Rows({P(Rec("r1", "m/a", 100, "A", "real", "silver", "ok", 0.30, 1.0)),
                           P(Rec("r2", "m/a", 100, "D", "clean-pr", "public", "ok", 0.05, 1.0))});
  CHECK_EQ(split.size(), std::size_t(2));

  // An untagged record is refused.
  std::vector<Row> out;
  std::string error;
  CHECK(!AggregateRows({P(Rec("r9", "m/a", 100, "", "", "", "ok", 0.1, 1.0))}, &out, &error));
  CHECK(error.find("no tier") != std::string::npos);

  // does-not-fit wins over ok within a row.
  const auto dnf = Rows({P(Rec("r1", "m/big", 3000, "D", "c", "public", "does-not-fit", 0, 0))});
  CHECK_EQ(dnf[0].status, std::string("does-not-fit"));
}

void TestDecidingTiers() {
  Deciding d = DecidingTiers({"A", "C", "D"});
  CHECK_EQ(d.tiers, (std::vector<std::string>{"D", "C"}));
  CHECK(d.provisional);
  CHECK(d.label.find("provisional") != std::string::npos);
  d = DecidingTiers({"A", "B", "C", "D"});
  CHECK_EQ(d.tiers, (std::vector<std::string>{"B", "C"}));
  CHECK(!d.provisional);
  CHECK_EQ(d.label, std::string("tiers B+C"));
  d = DecidingTiers({"B"});
  CHECK_EQ(d.label, std::string("tier B"));  // singular when only one tier decides
  d = DecidingTiers({"A"});
  CHECK(d.tiers.empty());
  d = DecidingTiers({"D"});
  CHECK_EQ(d.tiers, (std::vector<std::string>{"D"}));
}

std::vector<RunRecord> Fixture() {
  // Tier D (one condition) and tier C (two conditions), three fitting models and one that does not fit.
  std::vector<RunRecord> r;
  auto add = [&](const std::string& model, std::int64_t size, const std::string& tier, const std::string& cond,
                 double wer, double rtf, const std::string& status = "ok") {
    r.push_back(P(Rec(model + tier + cond, model, size, tier, cond, "public", status, wer, rtf)));
  };
  for (const auto& [model, size, wer_d, wer_c, rtf] :
       std::vector<std::tuple<std::string, int, double, double, double>>{
           {"best", 3000, 0.050, 0.100, 2.0},    // best WER, slow
           {"close-fast", 800, 0.051, 0.104, 0.5},   // within 5% relative of best, much faster
           {"far-fast", 100, 0.090, 0.200, 0.1}}) {  // fast but too inaccurate
    add(model, size, "D", "clean", wer_d, rtf);
    add(model, size, "C", "snr10", wer_c, rtf);
    add(model, size, "C", "snr0", wer_c * 2, rtf);
  }
  add("huge", 6000, "D", "clean", 0, 0, "does-not-fit");
  add("huge", 6000, "C", "snr10", 0, 0, "does-not-fit");
  add("huge", 6000, "C", "snr0", 0, 0, "does-not-fit");
  return r;
}

void TestSelection() {
  const auto rows = Rows(Fixture());
  std::vector<PooledModel> pooled;
  std::string error;
  CHECK(PoolForSelection(rows, "transcribe", {"D", "C"}, &pooled, &error));
  CHECK_EQ(pooled.size(), std::size_t(4));
  Selection s = SelectPooled(pooled);
  CHECK(s.index >= 0);
  if (s.index >= 0) CHECK_EQ(pooled[s.index].model_id, std::string("close-fast"));
  CHECK_EQ(s.rule, std::string("fastest-within-tolerance"));
  // Each tier counts equally: tier D 0.05, tier C mean(0.10, 0.20) = 0.15 -> pooled 0.10.
  for (const auto& p : pooled) {
    if (p.model_id == "best") {
      CHECK_NEAR(p.quality, 0.10, 1e-9);
      CHECK_NEAR(p.tier_quality.at("C"), 0.15, 1e-9);
    }
    if (p.model_id == "huge") CHECK_EQ(p.status, std::string("does-not-fit"));
  }
  // The model that does not fit is never picked, even though its missing WER reads as 0.
  for (const auto& p : pooled) CHECK(!(p.model_id == "huge" && p.status == "ok"));
}

void TestTie() {
  std::vector<RunRecord> r;
  r.push_back(P(Rec("a", "big", 900, "D", "c", "public", "ok", 0.10, 1.0)));
  r.push_back(P(Rec("b", "small", 300, "D", "c", "public", "ok", 0.10, 1.0)));
  std::vector<PooledModel> pooled;
  std::string error;
  CHECK(PoolForSelection(Rows(r), "transcribe", {"D"}, &pooled, &error));
  const Selection s = SelectPooled(pooled);
  CHECK(s.index >= 0);
  if (s.index >= 0) CHECK_EQ(pooled[s.index].model_id, std::string("small"));
  CHECK_EQ(s.rule, std::string("tie-smaller-model"));
}

void TestRefusals() {
  std::vector<PooledModel> pooled;
  std::string error;
  // Silver tier A never decides, alone or mixed with public tiers.
  auto records = Fixture();
  records.push_back(P(Rec("s", "best", 3000, "A", "real", "silver", "ok", 0.3, 2.0)));
  const auto rows = Rows(records);
  CHECK(!PoolForSelection(rows, "transcribe", {"A"}, &pooled, &error));
  CHECK(error.find("silver") != std::string::npos);
  CHECK(!PoolForSelection(rows, "transcribe", {"A", "D"}, &pooled, &error));
  CHECK(error.find("silver") != std::string::npos);
  // A tier with no records is refused rather than skipped.
  CHECK(!PoolForSelection(rows, "transcribe", {"B"}, &pooled, &error));
  CHECK(!PoolForSelection(rows, "transcribe", {}, &pooled, &error));
  // One tier holding two reference kinds is refused.
  std::vector<RunRecord> mixed = {P(Rec("a", "m", 1, "D", "c1", "public", "ok", 0.1, 1.0)),
                                  P(Rec("b", "m", 1, "D", "c2", "silver", "ok", 0.1, 1.0))};
  CHECK(!PoolForSelection(Rows(mixed), "transcribe", {"D"}, &pooled, &error));
  // Two distinct non-silver kinds in one tier are refused by the mixed-kinds rule itself.
  std::vector<RunRecord> kinds = {P(Rec("a", "m", 1, "D", "c1", "public", "ok", 0.1, 1.0)),
                                  P(Rec("b", "m", 1, "D", "c2", "synthetic", "ok", 0.1, 1.0))};
  error.clear();
  CHECK(!PoolForSelection(Rows(kinds), "transcribe", {"D"}, &pooled, &error));
  CHECK(error.find("mixes reference kinds") != std::string::npos);
}

void TestIncomplete() {
  std::vector<RunRecord> r = {P(Rec("a", "full", 1, "D", "c1", "public", "ok", 0.2, 1.0)),
                              P(Rec("b", "full", 1, "D", "c2", "public", "ok", 0.2, 1.0)),
                              P(Rec("c", "partial", 1, "D", "c1", "public", "ok", 0.01, 0.1))};
  std::vector<PooledModel> pooled;
  std::string error;
  CHECK(PoolForSelection(Rows(r), "transcribe", {"D"}, &pooled, &error));
  const Selection s = SelectPooled(pooled);
  CHECK(s.index >= 0);
  if (s.index >= 0) CHECK_EQ(pooled[s.index].model_id, std::string("full"));  // partial lacks condition c2
  bool saw = false;
  for (const auto& p : pooled) if (p.model_id == "partial") { saw = true; CHECK_EQ(p.status, std::string("incomplete")); }
  CHECK(saw);
}

void TestExclusions() {
  Exclusion e;
  CHECK(ParseExclusion("whisper.cpp/big=dominated on D+C", &e));
  CHECK_EQ(e.model_id, std::string("whisper.cpp/big"));
  CHECK_EQ(e.reason, std::string("dominated on D+C"));
  CHECK(!ParseExclusion("no-reason", &e));
  CHECK(!ParseExclusion("=reason", &e));
  CHECK(!ParseExclusion("id=", &e));

  // Tier B exists for `ok` and `late`; `big` has only D and C (tier A silver is ignored in the description).
  std::vector<RunRecord> r = {
      P(Rec("1", "ok", 100, "B", "t1", "public", "ok", 0.10, 0.5)), P(Rec("2", "ok", 100, "C", "c1", "public", "ok", 0.10, 0.5)),
      P(Rec("3", "late", 100, "C", "c1", "public", "ok", 0.05, 0.4)),  // lacks tier B: stays incomplete
      P(Rec("4", "big", 900, "C", "c1", "public", "ok", 0.80, 1.5)), P(Rec("5", "big", 900, "D", "d1", "public", "ok", 0.60, 1.5)),
      P(Rec("6", "big", 900, "A", "real", "silver", "ok", 0.30, 1.5))};
  const std::vector<Exclusion> ex = {{"big", "dominated"}, {"ghost", "never run"}};
  const std::vector<Row> rows = Rows(r);
  const auto info = DescribeExclusions(rows, ex);
  CHECK_EQ(info.size(), std::size_t(2));
  CHECK_EQ(info[0].tiers.size(), std::size_t(2));  // C and D, not the silver tier A
  CHECK(info[0].pooled_wer && *info[0].pooled_wer > 0.699 && *info[0].pooled_wer < 0.701);  // mean(0.80, 0.60)
  CHECK_EQ(info[0].runs, 3);
  CHECK(!info[1].pooled_wer && info[1].runs == 0);
  CHECK(WithoutExcluded(rows, ex).size() + 3 == rows.size());

  // The pick ignores the excluded model; an unlisted model without tier B is still "incomplete", never silently dropped.
  std::vector<PooledModel> pooled;
  std::string error;
  CHECK(PoolForSelection(WithoutExcluded(rows, ex), "transcribe", {"B", "C"}, &pooled, &error));
  bool saw_late = false;
  for (const auto& p : pooled) {
    CHECK(p.model_id != "big");
    if (p.model_id == "late") { saw_late = true; CHECK_EQ(p.status, std::string("incomplete")); }
  }
  CHECK(saw_late);

  const std::string md = RenderMarkdown(rows, Hardware(), {}, ex);
  CHECK(md.find("### Excluded models") != std::string::npos);
  CHECK(md.find("| big | dominated | C+D | 70.00% | 3 |") != std::string::npos);
  CHECK(md.find("| ghost | never run | none | - | 0 |") != std::string::npos);
  CHECK(md.find("| big (excluded) |") != std::string::npos);
  CHECK(md.find("**(pick)**") != std::string::npos && md.find("big **(pick)**") == std::string::npos);
  CHECK(RenderMarkdown(rows, Hardware(), {}).find("Excluded models") == std::string::npos);
}

void TestNoneFitAndDiarization() {
  std::vector<PooledModel> pooled;
  std::string error;
  CHECK(PoolForSelection(Rows({P(Rec("a", "m", 1, "D", "c", "public", "does-not-fit", 0, 0))}), "transcribe", {"D"},
                         &pooled, &error));
  CHECK_EQ(SelectPooled(pooled).index, -1);
  CHECK_EQ(SelectPooled(pooled).rule, std::string("none-fit"));

  const auto drows = Rows({P(Rec("d1", "sherpa", 30, "A", "real", "silver", "ok", 0, 0.1, "diarize")),
                           P(Rec("d2", "sherpa", 30, "A", "real", "silver", "ok", 0, 0.3, "diarize")),
                           P(Rec("d3", "sherpa", 30, "A", "real", "silver", "ok", 0, 0.2, "diarize"))});
  CHECK_EQ(drows.size(), std::size_t(1));
  CHECK_NEAR(drows[0].rtf_median, 0.2, 1e-9);
  CHECK_EQ(*drows[0].hypothesis_speakers, 3);
  const Selection s = SelectDiarization(drows);
  CHECK_EQ(s.index, 0);
  CHECK_EQ(s.rule, std::string("only-fitting-candidate"));
}

void TestMarkdown() {
  auto records = Fixture();
  records.push_back(P(Rec("s", "best", 3000, "A", "real", "silver", "ok", 0.3, 2.0)));
  Hardware hw;
  hw.cpu = "test cpu";
  hw.threads = 12;
  hw.accel = "cpu";
  const std::string md = RenderMarkdown(Rows(records), hw, {"nemo/x: not ONNX"});
  CHECK(md.find("silver reference, WER is approximate") != std::string::npos);
  CHECK(md.find("provisional: tiers D+C (tier B not available)") != std::string::npos);
  CHECK(md.find("does-not-fit") != std::string::npos);
  CHECK(md.find("Pick: **close-fast**") != std::string::npos);
  CHECK(md.find("nemo/x: not ONNX") != std::string::npos);
  CHECK(md.find("Accelerator actually used by the benchmark runs: cpu") != std::string::npos);
  CHECK(md.find("GPU: none, VRAM 0 MB") != std::string::npos);
  CHECK(md.find("GPU was detected but not used") == std::string::npos);
  // Every table separator row has as many cells as its header row.
  {
    std::istringstream lines(md);
    std::string prev, line;
    while (std::getline(lines, line)) {
      if (line.rfind("|---", 0) == 0) {
        CHECK(!prev.empty() && prev[0] == '|');
        std::size_t head = 0, sep = 0;
        for (char c : prev) head += c == '|';
        for (char c : line) sep += c == '|';
        CHECK_EQ(head, sep);
      }
      prev = line;
    }
  }
  // A GPU that is present but unused by a CPU-only engine is said so, not reported as "none".
  Hardware gpu_hw = hw;
  gpu_hw.accel = "cuda";
  gpu_hw.vram_mb = 4096;
  const std::string gpu_md = RenderMarkdown(Rows(records), gpu_hw, {});
  CHECK(gpu_md.find("GPU: present, name not detected, VRAM 4096 MB") != std::string::npos);
  CHECK(gpu_md.find("GPU was detected but not used") != std::string::npos);
  // Silver tier A is shown but its model rows never enter the pooled pick table.
  CHECK(md.find("WER tier A") == std::string::npos);
}

std::string RecT(const std::string& id, const std::string& model, const std::string& text, const std::string& audio_sha,
                 const std::string& ref_sha, const std::string& started, const std::string& status = "ok",
                 const std::string& error = "") {
  json record = {{"run_id", id}, {"task", "transcribe"}, {"status", status},
                 {"error", error.empty() ? json(nullptr) : json(error)},
                 {"tool", {{"git_commit", "abcdef0123456789"}}},
                 {"timestamps", {{"started_utc", started}}},
                 {"inputs", {{"audio_name", "real.wav"}, {"audio_sha256", audio_sha}, {"reference_sha256", ref_sha},
                             {"model", {{"id", model}, {"size_bytes", 10 * kMb}, {"file_sha256", "f00dfeed1234567890"}}},
                             {"settings", {{"tag.tier", "A"}, {"tag.condition", "real"}, {"tag.reference_kind", "silver"},
                                           {"accel_used", "cpu"}}}}},
                 {"metrics", {{"rtf", 1.0}, {"load_sec", 1.0}, {"audio_sec", 10.0}, {"peak_ram_mb", 100.0},
                              {"peak_vram_mb", nullptr}, {"wer", 0.1}}},
                 {"output", {{"text", text}}}};
  return record.dump();
}

void TestAgreementAndTraceability() {
  const std::string silver = "hola mundo cruel";
  const std::string audio = "aaaaaaaaaaaaaaaaaaaa", ref = Sha256Hex(silver);
  const std::vector<RunRecord> records = {
      P(RecT("run-b", "m2", "hola mundo", audio, ref, "2026-12-19T05:00:00Z")),
      P(RecT("run-a", "m1", "hola mundo cruel", audio, ref, "2026-12-19T04:00:00Z")),
      P(RecT("run-c", "m3", "", audio, ref, "2026-12-19T06:00:00Z", "does-not-fit", "weights too big | really"))};
  Agreement a;
  std::string error;
  CHECK(ComputeAgreement(records, "A", silver, &a, &error));
  CHECK_EQ(a.models, (std::vector<std::string>{"m1", "m2"}));  // m3 has no transcript
  CHECK_NEAR(a.wer[1][0], 1.0 / 3.0, 1e-9);  // m2 against m1: one deleted word of three
  CHECK_NEAR(a.wer[0][1], 1.0 / 2.0, 1e-9);  // m1 against m2: one inserted word over two
  CHECK_NEAR(a.wer[0][0], 0.0, 1e-9);
  CHECK_NEAR(*a.vs_silver[0], 0.0, 1e-9);
  CHECK_NEAR(*a.vs_silver[1], 1.0 / 3.0, 1e-9);
  const std::string md = RenderAgreement(a, "A");
  CHECK(md.find("agreement, not accuracy") != std::string::npos);
  CHECK(md.find("33.33%") != std::string::npos);

  // A silver text that does not match the recorded reference hash is not used.
  Agreement b;
  CHECK(ComputeAgreement(records, "A", "otro texto", &b, &error));
  CHECK(!b.vs_silver[0].has_value());
  CHECK(error.find("does not match") != std::string::npos);
  // Different recordings on one tier are refused, and so is a tier with no transcripts.
  std::vector<RunRecord> two = records;
  two.push_back(P(RecT("run-d", "m4", "hola", "bbbbbbbbbbbbbbbbbbbb", ref, "2026-12-19T07:00:00Z")));
  CHECK(!ComputeAgreement(two, "A", silver, &b, &error));
  CHECK(!ComputeAgreement(records, "D", silver, &b, &error));

  // Run index: IDs and 12-character hash prefixes, never transcript text.
  const std::string index = RenderRunIndex(records);
  CHECK(index.find("run-a") != std::string::npos && index.find("run-c") != std::string::npos);
  CHECK(index.find("aaaaaaaaaaaa |") != std::string::npos);
  CHECK(index.find("aaaaaaaaaaaaa") == std::string::npos);  // truncated to 12
  CHECK(index.find("f00dfeed1234") != std::string::npos);
  CHECK(index.find("abcdef012345") != std::string::npos);
  CHECK(index.find("hola mundo") == std::string::npos);

  // Chronological log: sorted by start time, failures listed, unrecorded attempts appended.
  const std::string log = RenderRunLog(records, {"2026-12-19T08:00:00Z FAILED (exit 1): whisper m9 item"});
  CHECK(log.find("run-a") < log.find("run-b"));
  CHECK(log.find("run-b") < log.find("run-c"));
  CHECK(log.find("does-not-fit") != std::string::npos);
  CHECK(log.find("weights too big   really") != std::string::npos);  // pipe sanitised
  CHECK(log.find("FAILED (exit 1): whisper m9 item") != std::string::npos);
  CHECK(RenderRunLog(records, {}).find("none") != std::string::npos);
  CHECK(log.find("hola mundo") == std::string::npos);

  // Every table row names its immutable runs.
  const std::string tables = RenderMarkdown(Rows(records), Hardware(), {});
  CHECK(tables.find("run-a") != std::string::npos);
}

std::string WithSettings(const std::string& text, const std::map<std::string, std::string>& extra) {
  json record = json::parse(text);
  for (const auto& kv : extra) record["inputs"]["settings"][kv.first] = kv.second;
  return record.dump();
}

void TestVariantAndRerun() {
  // Records without a variant tag are the whole-audio variant.
  const RunRecord whole = P(Rec("w1", "m/a", 100, "D", "clean", "public", "ok", 0.50, 0.2));
  CHECK_EQ(whole.variant, std::string("whole"));
  CHECK(whole.rerun.empty());
  const RunRecord split = P(WithSettings(Rec("s1", "m/a", 100, "D", "clean", "public", "ok", 0.05, 0.3), {{"tag.variant", "split"}}));
  CHECK_EQ(split.variant, std::string("split"));
  const auto only_split = SelectVariant({whole, split}, "split");
  CHECK_EQ(only_split.size(), static_cast<std::size_t>(1));
  CHECK_EQ(only_split[0].run_id, std::string("s1"));
  CHECK_EQ(SelectVariant({whole, split}, "whole").size(), static_cast<std::size_t>(1));

  // A rerun supersedes the older runs of its own cell only; other models, conditions and variants are untouched.
  const RunRecord old_run = P(Rec("o1", "m/a", 100, "D", "clean", "public", "ok", 0.10, 0.46));
  const RunRecord rerun = P(WithSettings(Rec("n1", "m/a", 100, "D", "clean", "public", "ok", 0.10, 0.17), {{"tag.rerun", "idle-machine"}}));
  const RunRecord other_model = P(Rec("o2", "m/b", 100, "D", "clean", "public", "ok", 0.10, 0.5));
  const RunRecord other_cond = P(Rec("o3", "m/a", 100, "D", "snr0", "public", "ok", 0.10, 0.5));
  const RunRecord other_variant = P(WithSettings(Rec("o4", "m/a", 100, "D", "clean", "public", "ok", 0.10, 0.5), {{"tag.variant", "split"}}));
  std::vector<std::string> dropped;
  const auto kept = ApplyRerunPrecedence({old_run, rerun, other_model, other_cond, other_variant}, &dropped);
  CHECK_EQ(dropped.size(), static_cast<std::size_t>(1));
  CHECK_EQ(dropped[0], std::string("o1"));
  CHECK_EQ(kept.size(), static_cast<std::size_t>(4));
  const auto rows = Rows(SelectVariant(kept, "whole"));
  for (const Row& row : rows) {
    if (row.model_id == "m/a" && row.condition == "clean") {
      CHECK_EQ(row.runs, 1);
      CHECK(row.rtf_median < 0.2);
    }
  }
  RunRecord old_cuda = old_run; old_cuda.run_id = "old-cuda"; old_cuda.accel = "cuda";
  RunRecord cpu_rerun = rerun; cpu_rerun.accel = "cpu";
  RunRecord old_cpu = old_run; old_cpu.accel = "cpu";
  const auto separated = ApplyRerunPrecedence({old_cpu, cpu_rerun, old_cuda}, &dropped);
  CHECK_EQ(separated.size(), static_cast<std::size_t>(2));
  CHECK_EQ(dropped.size(), static_cast<std::size_t>(1));
  CHECK_EQ(dropped[0], old_cpu.run_id);
  CHECK(std::any_of(separated.begin(), separated.end(), [](const auto& r) { return r.run_id == "old-cuda"; }));
  // Without any rerun nothing is dropped.
  CHECK_EQ(ApplyRerunPrecedence({old_run, other_model}, &dropped).size(), static_cast<std::size_t>(2));
  CHECK(dropped.empty());
}

}  // namespace

int main() {
  TestParseAndAggregate();
  TestDecidingTiers();
  TestSelection();
  TestTie();
  TestRefusals();
  TestIncomplete();
  TestNoneFitAndDiarization();
  TestMarkdown();
  TestVariantAndRerun();
  TestExclusions();
  TestAgreementAndTraceability();
  TEST_MAIN_END();
}

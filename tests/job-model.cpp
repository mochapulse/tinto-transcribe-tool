#include <iostream>
#include <string>

#include "tinto/job.hpp"

namespace {
int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}
}  // namespace

int main() {
  using tinto::CanTransition;
  using tinto::Job;
  using tinto::JobState;
  using tinto::Stage;
  using S = JobState;

  // Full table: every (from, to) pair, allowed ones listed explicitly.
  const bool allowed[5][5] = {
      // to:  pend   run    pause  compl  fail
      /*pending */ {false, true, false, false, false},
      /*running */ {false, false, true, true, true},
      /*paused  */ {false, true, false, false, true},
      /*complete*/ {false, false, false, false, false},
      /*failed  */ {false, true, false, false, false},
  };
  for (S from : tinto::kAllJobStates) {
    for (S to : tinto::kAllJobStates) {
      const bool want = allowed[static_cast<int>(from)][static_cast<int>(to)];
      Check(CanTransition(from, to) == want,
            std::string(tinto::ToString(from)) + " -> " + tinto::ToString(to) +
                (want ? " must be allowed" : " must be rejected"));
    }
  }

  // TransitionStage applies allowed transitions, leaves state on rejected ones,
  // and only touches the requested stage.
  for (Stage st : tinto::kAllStages) {
    for (S from : tinto::kAllJobStates) {
      for (S to : tinto::kAllJobStates) {
        Job job;
        job.stage(st).state = from;
        job.stage(st).error = "old";
        const bool ok = tinto::TransitionStage(job, st, to, "boom");
        Check(ok == CanTransition(from, to), "TransitionStage result matches table");
        Check(job.stage(st).state == (ok ? to : from), "state after TransitionStage");
        for (Stage other : tinto::kAllStages) {
          if (other != st) {
            Check(job.stage(other).state == S::kPending, "other stages untouched");
          }
        }
        if (ok && to == S::kFailed) Check(job.stage(st).error == "boom", "error stored");
        if (ok && to == S::kRunning) Check(job.stage(st).error.empty(), "error cleared");
        if (ok && to == S::kComplete) {
          Check(job.stage(st).percent == 100.0, "complete sets percent 100");
        }
        if (!ok) Check(job.stage(st).error == "old", "rejected leaves error");
      }
    }
  }

  // Names round trip.
  for (S s : tinto::kAllJobStates) {
    Check(tinto::ParseJobState(tinto::ToString(s)) == s, "state name round trip");
  }
  for (Stage s : tinto::kAllStages) {
    Check(tinto::ParseStage(tinto::ToString(s)) == s, "stage name round trip");
  }
  Check(!tinto::ParseJobState("bogus"), "unknown state rejected");
  Check(!tinto::ParseStage("bogus"), "unknown stage rejected");

  // JSON round trip preserves every field.
  Job job;
  job.tinto_version = "9.8.7";
  job.id = "20261218T175800Z-abc123";
  job.created = "2026-12-18T17:58:00Z";
  job.config_snapshot = "{\"quality\":\"fast\"}";
  job.committed_frames = 123456789012ULL;
  job.transcription_model = "ggml-small";
  job.diarization_model = "";
  job.record = {S::kRunning, 12.5, "cp-r", ""};
  job.transcribe = {S::kFailed, 40.0, "cp-t", "oops \"quoted\""};
  job.diarize = {S::kPaused, 0.0, "", ""};
  {
    // A job.json written before the version was recorded still reads, with no version.
    auto doc = tinto::ToJson(job);
    const auto at = doc.find("\"tinto_version\"");
    const auto line_end = doc.find('\n', at);
    doc.erase(at, line_end - at + 1);
    const auto old = tinto::FromJson(doc);
    Check(old.has_value() && old->tinto_version.empty(), "job.json without a version reads");
  }
  const std::string text = tinto::ToJson(job);
  const auto back = tinto::FromJson(text);
  Check(back.has_value(), "round trip parses");
  if (back) {
    Check(back->version == tinto::kJobFormatVersion, "version kept");
    Check(back->id == job.id && back->created == job.created, "id/created kept");
    Check(back->tinto_version == "9.8.7", "creating tinto version kept");
    Check(back->config_snapshot == job.config_snapshot, "config kept");
    Check(back->committed_frames == job.committed_frames, "watermark kept");
    Check(back->transcription_model == "ggml-small" && back->diarization_model.empty(),
          "models kept");
    for (Stage s : tinto::kAllStages) {
      const auto& a = job.stage(s);
      const auto& b = back->stage(s);
      Check(a.state == b.state && a.percent == b.percent && a.checkpoint == b.checkpoint &&
                a.error == b.error,
            std::string("stage kept: ") + tinto::ToString(s));
    }
  }
  Check(text.find("\"version\"") != std::string::npos, "version field present");

  // Invalid input is rejected.
  Check(!tinto::FromJson(""), "empty rejected");
  Check(!tinto::FromJson("{not json"), "garbage rejected");
  Check(!tinto::FromJson("[]"), "non-object rejected");
  std::string bad = text;
  bad.replace(bad.find("\"version\": 1"), 12, "\"version\": 99");
  Check(!tinto::FromJson(bad), "unsupported version rejected");
  bad = text;
  bad.replace(bad.find("\"running\""), 9, "\"flying\"");
  Check(!tinto::FromJson(bad), "unknown state rejected");
  bad = text;
  bad.replace(bad.find("12.5"), 4, "112.5");
  Check(!tinto::FromJson(bad), "percent > 100 rejected");

  if (failures != 0) return 1;
  std::cout << "job-model ok\n";
  return 0;
}

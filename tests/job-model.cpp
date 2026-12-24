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
    // A job.json without tinto_version is not of this format and is rejected.
    auto doc = tinto::ToJson(job);
    const auto at = doc.find("\"tinto_version\"");
    const auto line_end = doc.find('\n', at);
    doc.erase(at, line_end - at + 1);
    const auto old = tinto::FromJson(doc);
    Check(!old.has_value(), "job.json without tinto_version is rejected");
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

  // The optional name: absent means unnamed (older jobs), present round trips without a
  // format bump.
  Check(text.find("\"name\"") == std::string::npos, "unnamed job writes no name field");
  Check(back && back->name.empty(), "a job without name is unnamed");
  job.name = "Reunión \"A\" 会議";
  const auto named = tinto::FromJson(tinto::ToJson(job));
  Check(named && named->name == job.name, "name kept");
  Check(named && named->version == 1, "a name does not bump the format version");
  bad = tinto::ToJson(job);
  const auto name_at = bad.find("\"name\": ") + 8;
  bad.replace(name_at, bad.find('\n', name_at) - name_at, "7,");
  Check(!tinto::FromJson(bad), "non-string name rejected");

  // Name validation.
  const auto valid = [](const std::string& name) { return tinto::JobNameError(name).empty(); };
  const auto repeat = [](const std::string& piece, int n) {
    std::string out;
    for (int i = 0; i < n; ++i) out += piece;
    return out;
  };
  Check(valid("a") && valid("Project meeting") && valid(" padded ") && valid("..") &&
            valid("a/b\\c") && valid("Reunión 会議 \xF0\x9F\x8E\x99"),
        "plain Unicode text accepted");
  Check(valid(repeat("x", 120)) && valid(repeat("\xF0\x9F\x8E\x99", 120)),
        "120 code points accepted, whatever their byte length");
  Check(!valid(repeat("x", 121)) && !valid(repeat("é", 121)), "121 code points rejected");
  for (const char* blank : {"", " ", "   ", "\xC2\xA0", "\xE3\x80\x80", "\xE2\x80\x83 "}) {
    Check(!valid(blank), std::string("blank rejected: '") + blank + "'");
  }
  for (const std::string control : {std::string(1, '\0'), std::string("\n"), std::string("\t"),
                                    std::string("\x1b"), std::string("\x7f"),
                                    std::string("\xC2\x85"), std::string("\xC2\x9F"),
                                    std::string("\xE2\x80\xA8"), std::string("\xE2\x80\xA9")}) {
    Check(!valid("a" + control + "b"), "control character rejected");
  }
  for (const char* broken : {"\xff", "a\x80", "\xc3", "\xc0\xaf", "\xe0\x80\x80",
                             "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe2\x28\xa1"}) {
    Check(!valid(broken), "invalid UTF-8 rejected");
  }

  if (failures != 0) return 1;
  std::cout << "job-model ok\n";
  return 0;
}

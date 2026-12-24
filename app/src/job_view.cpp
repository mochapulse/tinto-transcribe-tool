#include "tinto/app/job_view.hpp"

#include <algorithm>
#include <cstdio>

namespace tinto::client {

namespace {

constexpr std::size_t kRecord = 0, kTranscribe = 1, kDiarize = 2;

bool Running(const app::StageView& stage) { return stage.state == "running" && stage.pid > 0; }

bool AnyRunning(const app::JobSummary& job) {
  return std::any_of(job.stages.begin(), job.stages.end(), Running);
}

StageBar Bar(const app::StageView& stage) {
  StageBar bar;
  bar.running = Running(stage);
  bar.failed = stage.state == "failed";
  bar.paused = stage.state == "paused";
  bar.complete = stage.state == "complete";
  bar.fraction = bar.complete ? 1.0 : std::clamp(stage.percent / 100.0, 0.0, 1.0);
  return bar;
}

}  // namespace

const char* ToString(Phase phase) {
  switch (phase) {
    case Phase::kNoJobs: return "No recordings yet";
    case Phase::kReady: return "Ready";
    case Phase::kStarting: return "Starting\xE2\x80\xA6";
    case Phase::kRecording: return "Recording";
    case Phase::kStopping: return "Stopping\xE2\x80\xA6";
    case Phase::kTranscribing: return "Transcribing";
    case Phase::kDiarizing: return "Diarizing";
    case Phase::kPaused: return "Paused";
    case Phase::kFailed: return "Failed";
  }
  return "Ready";
}

JobView JobTracker::Update(const std::vector<app::JobSummary>& jobs, Pending pending,
                           std::int64_t now_ms) {
  const app::JobSummary* recording = nullptr;
  const app::JobSummary* running = nullptr;
  const app::JobSummary* newest = nullptr;
  for (const auto& job : jobs) {
    if (!job.valid) continue;
    newest = &job;
    if (Running(job.stages[kRecord])) recording = &job;
    if (AnyRunning(job)) running = &job;
  }
  const app::JobSummary* shown = recording ? recording : running ? running : newest;

  // How long the newest job has looked interrupted.
  bool starting_up = false;
  if (!recording && newest && newest->stages[kRecord].interrupted) {
    if (interrupted_id_ != newest->id) {
      interrupted_id_ = newest->id;
      interrupted_since_ms_ = now_ms;
    }
    starting_up = now_ms - interrupted_since_ms_ < kInterruptedGraceMs;
    if (starting_up) shown = newest;
  } else {
    interrupted_id_.clear();
  }

  std::string handoff;  // set below while an automatic stage is about to start
  JobView view;
  if (pending == Pending::kStart && !recording) view.phase = Phase::kStarting;
  if (!shown) return view;

  view.job_id = shown->id;
  view.name = shown->name;
  view.created = shown->created;
  view.busy = AnyRunning(*shown) || starting_up;
  if (recording) view.recording_id = recording->id;
  for (std::size_t i = 0; i < view.stages.size(); ++i) view.stages[i] = Bar(shown->stages[i]);

  if (recording) {
    view.phase = pending == Pending::kStop ? Phase::kStopping : Phase::kRecording;
  } else if (pending == Pending::kStart || starting_up) {
    view.phase = Phase::kStarting;
    for (auto& bar : view.stages) bar.failed = false;
    return view;
  } else if (pending == Pending::kStop) {
    view.phase = Phase::kStopping;
  } else if (Running(shown->stages[kTranscribe])) {
    view.phase = Phase::kTranscribing;
  } else if (Running(shown->stages[kDiarize])) {
    view.phase = Phase::kDiarizing;
  } else {
    view.phase = Phase::kReady;
    const auto has = [&](const char* state) {
      return std::any_of(shown->stages.begin(), shown->stages.end(),
                         [&](const app::StageView& s) { return s.state == state; });
    };
    if (has("failed")) {
      view.phase = Phase::kFailed;
    } else if (has("paused")) {
      view.phase = Phase::kPaused;
    } else if (shown->auto_process && view.stages[kRecord].complete &&
               !view.stages[kDiarize].complete) {
      // Between two automatic stages the next worker has not started yet. A finished
      // diarization means the flow already ran (its transcript may have been deleted since).
      Phase next = Phase::kReady;
      if (shown->stages[kTranscribe].state == "pending") next = Phase::kTranscribing;
      else if (view.stages[kTranscribe].complete && shown->stages[kDiarize].state == "pending")
        next = Phase::kDiarizing;
      if (next != Phase::kReady) {
        handoff = shown->id + ' ' + ToString(next);
        if (handoff_ != handoff) {
          handoff_ = handoff;
          handoff_since_ms_ = now_ms;
        }
        if (now_ms - handoff_since_ms_ < kHandoffGraceMs) view.phase = next;
      }
    }
  }
  if (handoff.empty()) handoff_.clear();
  for (const auto& stage : shown->stages) {
    if (stage.state == "failed" && !stage.error.empty()) {
      view.problem = stage.error;
      break;
    }
  }
  return view;
}

std::optional<std::int64_t> ParseUtcSeconds(const std::string& text) {
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
#ifdef _MSC_VER
  const int read = sscanf_s(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &year, &month, &day, &hour,
                            &minute, &second);
#else
  const int read = std::sscanf(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &year, &month, &day, &hour,
                               &minute, &second);
#endif
  if (read != 6 || month < 1 || month > 12 || day < 1 || day > 31) return std::nullopt;
  // Days from civil date (proleptic Gregorian calendar).
  const int y = year - (month <= 2 ? 1 : 0);
  const int era = y / 400;
  const int yoe = y - era * 400;
  const int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const std::int64_t days = era * 146097ll + doe - 719468;
  return days * 86400 + hour * 3600 + minute * 60 + second;
}

std::string FormatClock(std::int64_t seconds) {
  const long long s = std::max<std::int64_t>(seconds, 0);
  char text[32];
  std::snprintf(text, sizeof text, "%02lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60);
  return text;
}

void WaveColumns(const float* samples, std::size_t count, std::uint64_t end, std::size_t bucket,
                 Column* columns, std::size_t n) {
  std::fill(columns, columns + n, Column{});
  if (bucket == 0 || n == 0 || count == 0 || end < count) return;
  const std::uint64_t first = end - count;       // running number of samples[0]
  const std::uint64_t last_full = end / bucket;  // columns before this one are complete
  for (std::size_t i = 0; i < n; ++i) {
    const std::uint64_t behind = n - i;  // 1 is the rightmost column
    if (last_full < behind) continue;
    const std::uint64_t from = (last_full - behind) * bucket;
    Column column;
    for (std::uint64_t at = std::max(from, first); at < from + bucket && at < end; ++at) {
      const float value = samples[at - first];
      column.low = std::min(column.low, value);
      column.high = std::max(column.high, value);
    }
    columns[i] = column;
  }
}

}  // namespace tinto::client

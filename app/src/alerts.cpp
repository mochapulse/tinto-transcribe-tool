#include "tinto/app/alerts.hpp"

#include <algorithm>

#include "tinto/app/job_view.hpp"

namespace tinto::app {

namespace {

Alert Make(std::string what, const std::string& job_id, const std::string& name) {
  return {"tinto: " + what, name.empty() ? "Job " + job_id : name};
}

}  // namespace

Alert CompletionAlert(const std::string& job_id, const std::string& name) {
  return Make("job complete", job_id, name);
}

Alert FailureAlert(Stage stage, const std::string& job_id, const std::string& name) {
  const char* what = stage == Stage::kRecord       ? "recording failed"
                     : stage == Stage::kTranscribe ? "transcription failed"
                                                   : "diarization failed";
  return Make(what, job_id, name);
}

}  // namespace tinto::app

namespace tinto::client {

std::vector<app::Alert> AlertTracker::Update(const std::vector<app::JobSummary>& jobs,
                                             std::int64_t now_ms, std::int64_t now_utc_seconds) {
  std::vector<app::Alert> alerts;
  for (const auto& job : jobs) {
    if (!job.valid) continue;
    bool complete = true, failed = false, running = false;
    for (const auto& stage : job.stages) {
      complete = complete && stage.state == "complete";
      failed = failed || stage.state == "failed";
      running = running || (stage.state == "running" && stage.pid > 0);
    }

    auto entry = seen_.find(job.id);
    if (entry == seen_.end()) {
      entry = seen_.emplace(job.id, Seen{}).first;
      const auto created = ParseUtcSeconds(job.created);
      // Creation times have whole seconds: allow the one the first list fell in.
      const bool is_new =
          since_utc_seconds_ && created && *created >= *since_utc_seconds_ - 1;
      if (!is_new) {
        Seen& seen = entry->second;
        for (std::size_t i = 0; i < job.stages.size(); ++i) {
          seen.failure_told[i] = job.stages[i].state == "failed";
        }
        seen.complete = complete;
        seen.deleted_output = !running && !failed && job.stages[2].state == "complete" &&
                              job.stages[1].state == "pending";
        continue;
      }
    }

    Seen& seen = entry->second;
    for (std::size_t i = 0; i < job.stages.size(); ++i) {
      const auto& stage = job.stages[i];
      if (stage.state != "failed") {
        seen.failure_told[i] = false;
        seen.interrupted_since_ms[i].reset();
        continue;
      }
      if (seen.failure_told[i]) continue;
      // A starting worker is briefly reported as interrupted.
      if (stage.interrupted) {
        if (!seen.interrupted_since_ms[i]) seen.interrupted_since_ms[i] = now_ms;
        if (now_ms - *seen.interrupted_since_ms[i] < kInterruptedGraceMs) continue;
      }
      seen.failure_told[i] = true;
      alerts.push_back(app::FailureAlert(static_cast<app::Stage>(i), job.id, job.name));
    }

    if (running || failed) seen.deleted_output = false;
    if (complete && !seen.complete) {
      // Restoring a deleted transcript completes a job again without any work.
      if (!seen.deleted_output) alerts.push_back(app::CompletionAlert(job.id, job.name));
      seen.deleted_output = false;
    } else if (!complete && seen.complete && !running && !failed) {
      seen.deleted_output = true;
    }
    seen.complete = complete;
  }
  if (!since_utc_seconds_) since_utc_seconds_ = now_utc_seconds;
  return alerts;
}

}  // namespace tinto::client

// Use cases that read, rename or finish jobs: list, status, rename, stop, align.
#include <chrono>
#include <utility>

#include "internal.hpp"
#include "tinto/align.hpp"
#include "tinto/app/app.hpp"
#include "tinto/job_process.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"

namespace tinto::app {

using internal::FindJob;
using internal::ToCore;

App::App(Services services) : services_(std::move(services)) {}

JobsResult App::ListJobs() {
  JobsResult result;
  for (const auto& id : tinto::jobs::ListJobIds()) {
    Recover(id, true);
    const auto job = tinto::jobs::LoadJob(id);
    if (!job) {
      JobSummary invalid;
      invalid.id = id;
      invalid.created = "?";
      invalid.valid = false;
      result.jobs.push_back(std::move(invalid));
      continue;
    }
    result.jobs.push_back(internal::SummaryOf(*job));
  }
  return result;
}

StatusResult App::Status(const StatusRequest& request) {
  StatusResult result;
  std::string error;
  auto job = FindJob("status", request.job_id, error);
  if (job) {
    Recover(request.job_id, true);
    job = FindJob("status", request.job_id, error);
  }
  if (!job) {
    result.outcome = Failure(error);
    return result;
  }
  result.job = internal::SummaryOf(*job);
  result.committed_frames = job->committed_frames;
  result.committed_seconds = static_cast<double>(job->committed_frames) / 16000.0;
  return result;
}

RenameResult App::Rename(const RenameRequest& request) {
  RenameResult result;
  if (const auto invalid = tinto::JobNameError(request.name); !invalid.empty()) {
    result.outcome = Usage("rename: " + invalid);
    return result;
  }
  std::string error;
  if (!FindJob("rename", request.job_id, error)) {
    result.outcome = Failure(error);
    return result;
  }
  // The locked update keeps the progress stage workers checkpoint at the same time.
  if (!tinto::jobs::UpdateJob(request.job_id, [&](tinto::Job& job) {
        job.name = request.name;
        return true;
      })) {
    result.outcome = Failure("rename: could not update job " + request.job_id);
    return result;
  }
  result.job_id = request.job_id;
  result.name = request.name;
  return result;
}

StopResult App::StopStage(const StopRequest& request) {
  StopResult result;
  const std::string stage_name = ToString(request.stage);
  const tinto::Stage stage = ToCore(request.stage);
  std::string error;
  auto job = FindJob("stop", request.job_id, error);
  if (job) {
    Recover(request.job_id, false);
    job = FindJob("stop", request.job_id, error);
  }
  if (!job) {
    result.outcome = Failure(error);
    return result;
  }

  const std::string prefix = "stop: " + stage_name + " of job " + request.job_id;
  if (!tinto::jobs::IsStageWorkerAlive(request.job_id, stage)) {
    const auto view = internal::ViewOf(*job, stage);
    result.outcome = Failure(prefix + " is not running (state: " + view.state +
                             (view.interrupted ? ", interrupted" : "") + ")");
    return result;
  }
  // Only this stage's worker is signalled; the other stages are not touched.
  if (!tinto::jobs::RequestStageStop(request.job_id, stage)) {
    result.outcome = Failure("");
    return result;
  }
  constexpr auto kStopWait = std::chrono::seconds(30);
  if (!tinto::jobs::WaitStageWorkerExit(request.job_id, stage, kStopWait)) {
    result.outcome =
        Failure(prefix + " did not stop within " + std::to_string(kStopWait.count()) + " seconds");
    return result;
  }
  const auto after = tinto::jobs::LoadJob(request.job_id);
  result.state = after ? tinto::ToString(after->stage(stage).state) : "unknown";
  return result;
}

AlignResult App::Align(const AlignRequest& request) {
  AlignResult result;
  result.job_id = request.job_id;
  std::string error;
  const auto job = FindJob("align", request.job_id, error);
  if (!job) {
    result.outcome = Failure(error);
    return result;
  }
  if ((!request.transcribe_run.empty() && !internal::ValidId(request.transcribe_run)) ||
      (!request.diarize_run.empty() && !internal::ValidId(request.diarize_run))) {
    result.outcome = Failure("align: invalid run ID");
    return result;
  }
  const auto aligned =
      tinto::AlignJob(request.job_id, request.transcribe_run, request.diarize_run);
  if (!aligned.ok) {
    result.outcome = Failure("align: " + aligned.error);
    return result;
  }
  result.run_id = aligned.run_id;
  result.aligned_path = aligned.aligned_path;
  result.speakers = aligned.speakers;
  result.labeled_segments = aligned.labeled_segments;
  result.changed = aligned.changed;
  return result;
}

}  // namespace tinto::app

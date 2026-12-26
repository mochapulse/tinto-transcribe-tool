// Use cases that read, rename or finish jobs: list, status, rename, stop, align; the runs of a
// job and the input devices.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

#include "internal.hpp"
#include "json.hpp"
#include "tinto/align.hpp"
#include "tinto/app/app.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/job_process.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"

namespace tinto::app {

using internal::FindJob;
using internal::ToCore;

namespace {

namespace fs = std::filesystem;

std::string ReadText(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// The runs under <job>/<stage>/: one directory each, described by `meta_name`, with `latest`
// naming the default one. `fill` completes a run from its metadata.
template <typename Fill>
std::vector<RunInfo> ReadRuns(const fs::path& stage_dir, const char* meta_name, Fill fill) {
  std::vector<RunInfo> runs;
  auto latest = ReadText(stage_dir / "latest");
  latest.erase(latest.find_last_not_of(" \r\n") + 1);
  std::error_code ec;
  for (fs::directory_iterator it(stage_dir, ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_directory(ec)) continue;
    const auto meta = nlohmann::json::parse(ReadText(it->path() / meta_name), nullptr, false);
    RunInfo run;
    run.run_id = it->path().filename().u8string();
    run.latest = run.run_id == latest;
    const auto text = [&](const char* key) {
      if (!meta.is_object()) return std::string();
      const auto found = meta.find(key);
      return found != meta.end() && found->is_string() ? found->template get<std::string>()
                                                       : std::string();
    };
    run.model = text("model");
    run.started = text("started");
    run.finished = text("finished");
    fill(it->path(), meta, text, run);
    runs.push_back(std::move(run));
  }
  // Run IDs are timestamps: name order is creation order.
  std::sort(runs.begin(), runs.end(),
            [](const RunInfo& a, const RunInfo& b) { return a.run_id < b.run_id; });
  return runs;
}

std::string PathIfPresent(const fs::path& path) {
  std::error_code ec;
  return fs::is_regular_file(path, ec) ? path.u8string() : std::string();
}

}  // namespace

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

RunsResult App::Runs(const RunsRequest& request) {
  RunsResult result;
  std::string error;
  if (!FindJob("runs", request.job_id, error)) {
    result.outcome = Failure(error);
    return result;
  }
  result.job_id = request.job_id;
  result.transcribe = ReadRuns(
      tinto::jobs::JobDir(request.job_id) / "transcribe", "run.json",
      [](const fs::path& dir, const nlohmann::json&, const auto& text, RunInfo& run) {
        run.state = text("state");
        run.path = PathIfPresent(dir / "transcript.md");
      });
  result.diarize = ReadRuns(
      tinto::DiarizeDir(request.job_id), "meta.json",
      [](const fs::path& dir, const nlohmann::json& meta, const auto&, RunInfo& run) {
        // meta.json is written only when a run is published.
        run.state = meta.is_object() ? "complete" : "incomplete";
        if (meta.is_object() && meta.contains("speakers") && meta["speakers"].is_number_integer()) {
          run.speakers = meta["speakers"].get<int>();
        }
        run.path = PathIfPresent(dir / "aligned.md");
      });
  return result;
}

DevicesResult App::Devices() {
  DevicesResult result;
  if (services_.list_inputs) result.inputs = services_.list_inputs();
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

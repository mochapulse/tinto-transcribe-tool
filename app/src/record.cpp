// The record stage: create (or adopt) a job and record into it.
#include <filesystem>
#include <future>
#include <iostream>
#include <utility>

#include "internal.hpp"
#include "json.hpp"
#include "tinto/app/app.hpp"
#include "tinto/daemon.hpp"
#include "tinto/job_name.hpp"
#include "tinto/job_process.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"
#include "tinto/paths.hpp"

namespace tinto::app {

namespace {

// The detached worker is a fresh `tinto` process that re-runs the record command in the
// foreground; the job created by the launching process travels in this variable so that
// only one job exists per recording.
constexpr const char* kJobEnv = "TINTO_RECORD_JOB";

}  // namespace

void App::StartCompanion() {
  if (!services_.start_companion) return;
  try {
    services_.start_companion();
  } catch (const std::exception& error) {
    std::cerr << "record: could not start the tray: " << error.what() << '\n';
  }
}

RecordResult App::Record(const RecordRequest& request, const Progress& progress) {
  if (const auto invalid = RecordOptionsError(request.source, request.device); !invalid.empty()) {
    RecordResult result;
    result.outcome = Usage("record: " + invalid);
    return result;
  }
  if (request.name) {
    if (const auto invalid = tinto::JobNameError(*request.name); !invalid.empty()) {
      RecordResult result;
      result.outcome = Usage("record: " + invalid);
      return result;
    }
  }
  return RecordJob(request, progress);
}

RecordResult App::RecordJob(const RecordRequest& request, const Progress& progress) {
  RecordResult result;
  const auto fail = [&](std::string message) {
    result.outcome = Failure(std::move(message));
    return result;
  };
  if (const auto gate = internal::ProfileGate("record"); !gate.ok()) {
    result.outcome = gate;
    return result;
  }
  tinto::paths::ensure_layout();

  const auto existing_pid = tinto::ReadPid();
  if (existing_pid > 0 && tinto::IsProcessAlive(existing_pid)) {
    return fail("record: another recording is already running (PID " +
                std::to_string(existing_pid) + ")");
  }
  std::string error;
  if (!services_.recorder->Check(error)) return fail("record: " + error);

  // Create the job before detaching so its ID reaches this terminal.
  tinto::Job job;
  const std::string existing_id = request.job_id;
  const std::string inherited = internal::TakeEnv(kJobEnv);
  const std::string adopt_id = !existing_id.empty() ? existing_id
                               : request.foreground  ? inherited
                                                     : std::string();
  bool adopted = false;
  if (!adopt_id.empty()) {
    if (auto existing = internal::ValidId(adopt_id) ? tinto::jobs::LoadJob(adopt_id) : std::nullopt;
        existing && existing->record.state == tinto::JobState::kPending &&
        !existing->audio_deleted) {
      job = *existing;
      adopted = true;
    } else if (!existing_id.empty()) {
      return fail("record: job " + existing_id +
                  " is missing or its record stage is not pending");
    } else {
      // A queued worker whose job was deleted must not record into a new one.
      return fail("record: job " + adopt_id + " no longer exists or is not pending; nothing was recorded");
    }
  }
  if (!adopted) {
    nlohmann::json config{{"source", ToString(request.source)}};
    if (request.process) config["auto_process"] = true;
    job.config_snapshot = config.dump();
    // A number is reserved only when no name was given. Without one the job is still recorded.
    job.name = request.name ? *request.name
                            : tinto::jobs::ReserveDefaultJobName().value_or("");
    if (!tinto::jobs::CreateJob(job)) {
      return fail("record: cannot create a job under " + tinto::jobs::JobsDir().string());
    }
    if (progress.job_created) progress.job_created(job.id);
  }
  if (adopted && request.name) {
    if (!tinto::jobs::UpdateJob(job.id, [&](tinto::Job& existing) {
          if (existing.record.state != tinto::JobState::kPending) return false;
          existing.name = job.name = *request.name;
          return true;
        })) return fail("record: could not name job " + job.id);
  }
  if (adopted && request.process && !internal::AutomaticProcessing(job)) {
    if (!tinto::jobs::UpdateJob(job.id, [&](tinto::Job& existing) {
          if (existing.record.state != tinto::JobState::kPending) return false;
          auto config = nlohmann::json::parse(existing.config_snapshot, nullptr, false);
          if (!config.is_object()) config = nlohmann::json::object();
          config["auto_process"] = true;
          existing.config_snapshot = job.config_snapshot = config.dump();
          return true;
        })) return fail("record: could not enable automatic processing for " + job.id);
  }
  result.job_id = job.id;
  // Names the process that is to record, so that its death before the recording starts is seen.
  // Released on every normal return; a crash leaves it.
  struct Marker {
    std::string id;
    bool held;
    ~Marker() {
      if (held) tinto::jobs::ReleaseWorkerMarker(id, tinto::Stage::kRecord);
    }
  } marker{job.id, tinto::jobs::ClaimWorkerMarker(job.id, tinto::Stage::kRecord)};
  // A job created by this command that never started recording is removed; one
  // that started, or that the caller already owned, keeps its state.
  const bool owns_job = existing_id.empty();
  const auto drop_unstarted_job = [&] {
    if (!owns_job) return;
    const auto loaded = tinto::jobs::LoadJob(job.id);
    if (loaded && loaded->record.state == tinto::JobState::kPending) {
      std::error_code ec;
      std::filesystem::remove_all(tinto::jobs::JobDir(job.id), ec);
    }
  };

  if (!request.foreground) {
    std::string exe_error;
    const auto exe = internal::WorkerExecutable(services_.worker_executable, exe_error);
    if (exe.empty()) {
      drop_unstarted_job();
      return fail("record: " + exe_error);
    }
    tinto::WorkerLaunch launch;
    launch.executable = exe;
    if (existing_id.empty()) {
      launch.args = {"record", "--foreground"};
    } else {
      launch.args = {"start", existing_id, "--stage", "record", "--foreground"};
    }
    if (request.source != Source::kDefault) {
      launch.args.push_back("--source");
      launch.args.push_back(ToString(request.source));
    }
    if (!request.device.empty()) {
      launch.args.push_back("--device");
      launch.args.push_back(request.device);
    }
    launch.log_path = tinto::paths::logs_dir() / "tinto.log";
    launch.marker = tinto::jobs::WorkerMarkerPath(job.id, tinto::Stage::kRecord);
    internal::SetEnv(kJobEnv, job.id);
    const auto started = tinto::LaunchWorker(launch);
    // Only the worker may see the variable; the companion started below must not inherit it.
    internal::TakeEnv(kJobEnv);
    if (started.status == tinto::LaunchStatus::kFailed) {
      drop_unstarted_job();
      return fail("record: " + started.error);
    }
    result.launch = started.status == tinto::LaunchStatus::kStarted ? LaunchState::kStarted
                                                                    : LaunchState::kStarting;
    result.worker_pid = started.pid;
    result.log_path = launch.log_path.string();
    StartCompanion();
    return result;
  }

  tinto::WorkerControl worker;
  if (!worker.Acquire()) {
    drop_unstarted_job();
    return fail("");
  }
  tinto::jobs::StagePidFile stage_pid(job.id, tinto::Stage::kRecord);
  RecordRun run;
  run.job_id = job.id;
  run.source = request.source;
  run.device = request.device;
  run.foreground = request.foreground;
  run.worker = &worker;
  std::future<void> transcription;
  std::function<void()> start_transcription;
  if (internal::AutomaticProcessing(job)) {
    start_transcription = [&] {
      // The Windows launcher can wait for worker readiness. Keep capture on its own thread.
      try {
        transcription = std::async(std::launch::async, [this, id = job.id] {
          StageRequest stage;
          stage.job_id = id;
          stage.stage = Stage::kTranscribe;
          const auto result = StartStage(stage);
          ReportLaunchFailure(id, Stage::kTranscribe, result.outcome);
        });
      } catch (const std::exception& error) {
        ReportLaunchFailure(job.id, Stage::kTranscribe, Failure(error.what()));
      }
    };
  }
  // A detached worker was already given a companion by the process that launched it.
  const bool is_worker = request.foreground && !inherited.empty();
  std::future<void> companion;
  run.ready = [&] {
    if (!is_worker) {
      // Capture must not wait for the process to start.
      try {
        companion = std::async(std::launch::async, [this] { StartCompanion(); });
      } catch (const std::exception& error) {
        std::cerr << "record: could not start the tray: " << error.what() << '\n';
      }
    }
    if (start_transcription) start_transcription();
  };
  const bool ran = services_.recorder->Run(run, error);
  if (!ran) drop_unstarted_job();
  AlertStageEnd(job.id, Stage::kRecord);  // says nothing unless the recording failed
  if (!ran) {
    return fail(error.empty() ? std::string() : "record: " + error);
  }
  if (transcription.valid()) {
    try {
      transcription.get();
    } catch (const std::exception& error) {
      ReportLaunchFailure(job.id, Stage::kTranscribe, Failure(error.what()));
    }
  }
  result.recorded = true;
  return result;
}

}  // namespace tinto::app

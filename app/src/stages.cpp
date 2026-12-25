// start / resume of a stage and the stage workers.
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <memory>
#include <set>
#include <utility>

#include "internal.hpp"
#include "json.hpp"
#include "tinto/app/app.hpp"
#include "tinto/daemon.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/job_process.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"
#include "tinto/paths.hpp"
#include "tinto/profile.hpp"
#include "tinto/transcribe_stage.hpp"

namespace tinto::app {

namespace {

namespace fs = std::filesystem;
using internal::FindJob;
using internal::Percent;
using internal::ToCore;

// Options that make sense for one stage only. The first violated rule is reported.
bool CheckOptionsFit(const StageRequest& r, std::string& error) {
  const struct {
    const char* option;
    bool given;
    std::set<Stage> stages;
  } rules[] = {{"--model", r.model.has_value(), {Stage::kTranscribe}},
               {"--lang", r.lang.has_value(), {Stage::kTranscribe}},
               {"--threads", r.threads.has_value(), {Stage::kTranscribe, Stage::kDiarize}},
               {"--speakers", r.speakers.has_value(), {Stage::kDiarize}},
               {"--source", r.source.has_value(), {Stage::kRecord}},
               {"--device", r.device.has_value(), {Stage::kRecord}}};
  for (const auto& rule : rules) {
    if (rule.given && !rule.stages.count(r.stage)) {
      error = std::string(rule.option) + " does not apply to the " + ToString(r.stage) + " stage";
      return false;
    }
  }
  if (r.threads && *r.threads < 1) {
    error = "--threads must be a positive integer";
    return false;
  }
  if (r.speakers && *r.speakers < 1) {
    error = "--speakers must be a positive integer";
    return false;
  }
  return true;
}

// Records the model a stage runs with in the job's config snapshot.
void RecordModel(const std::string& job_id, const char* stage_key, const std::string& model_id) {
  tinto::jobs::UpdateJob(job_id, [&](tinto::Job& j) {
    nlohmann::json snapshot = nlohmann::json::object();
    const auto parsed = nlohmann::json::parse(j.config_snapshot, nullptr, false);
    if (parsed.is_object()) snapshot = parsed;
    snapshot["models"][stage_key] = model_id;
    j.config_snapshot = snapshot.dump();
    return true;
  });
}

std::string ConfiguredDiarizationModel() {
  return internal::StageConfig("").diarization_model;
}

StageResult RunTranscribeWorker(IModelFactory& models, const StageRequest& request,
                                const ResolvedModel& model, tinto::WorkerControl& worker) {
  StageResult result;
  result.job_id = request.job_id;
  const auto profile = tinto::ReadProfile();
  const std::string lang =
      request.lang && !request.lang->empty() ? *request.lang : (profile ? profile->lang : "es");
  const int threads = request.threads ? *request.threads
                                      : (profile ? std::max(profile->threads_batch, 1) : 0);
  const auto transcriber = models.MakeTranscriber(model, lang, threads);
  if (!transcriber) {
    result.outcome = Failure("transcribe: no transcription backend in this build");
    return result;
  }
  const auto tuning = models.Tuning();
  tinto::TranscribeOptions options;
  options.job_id = request.job_id;
  options.model_id = model.id;
  options.settings = nlohmann::json{{"lang", lang}, {"threads", threads}}.dump();
  options.cancel = [&worker] { return worker.StopRequested(); };
  if (tuning.transcribe_window_frames) options.window_frames = *tuning.transcribe_window_frames;
  if (tuning.transcribe_poll_interval) options.poll_interval = *tuning.transcribe_poll_interval;
  const auto run = tinto::RunTranscribeStage(*transcriber, options);
  result.ran = true;
  result.state = tinto::ToString(run.state);
  result.run_id = run.run_id;
  result.percent = run.percent;
  result.backend = run.backend;
  if (run.state == tinto::JobState::kFailed) {
    result.outcome = Failure("transcribe: " + run.error);
  }
  return result;
}

StageResult RunDiarizeWorker(IModelFactory& models, const StageRequest& request,
                             tinto::WorkerControl& worker) {
  StageResult result;
  result.job_id = request.job_id;
  const auto profile = tinto::ReadProfile();
  const int threads = request.threads ? *request.threads
                                      : (profile ? std::max(profile->threads_batch, 1) : 2);
  const auto diarizer = models.MakeDiarizer(threads, request.speakers.value_or(0));
  if (!diarizer) {
    result.outcome = Failure("diarize: this build has no speaker diarization support");
    return result;
  }
  tinto::DiarizeOptions options;
  options.cancel = [&worker] { return worker.StopRequested(); };
  options.pending_only = request.pending_only;
  if (const auto chunk = models.Tuning().diarize_chunk_frames) options.chunk_frames = *chunk;
  const auto run = tinto::RunDiarizeStage(request.job_id, *diarizer, options);
  const auto state = run.state;
  result.ran = true;
  result.state = tinto::ToString(state);
  result.run_id = run.run_id;
  if (!run.ok && run.state != tinto::JobState::kPaused) {
    result.outcome = Failure("diarize: " + run.error);
  }
  return result;
}

}  // namespace

void App::AlertStageEnd(const std::string& job_id, Stage stage) {
  if (!services_.notify) return;
  try {
    const auto job = tinto::jobs::LoadJob(job_id);
    if (!job) return;
    if (job->stage(ToCore(stage)).state == tinto::JobState::kFailed) {
      services_.notify(FailureAlert(stage, job_id, job->name));
    } else if (internal::ClaimCompletionAlert(job_id)) {
      services_.notify(CompletionAlert(job_id, job->name));
    }
  } catch (const std::exception& error) {
    std::cerr << "notification not delivered: " << error.what() << '\n';
  }
}

void App::AlertInterrupted(const JobSummary& job) {
#ifdef _WIN32
  // The Windows tray announces interrupted stages itself, after a grace period: a worker that is
  // still starting looks interrupted for a moment there.
  static_cast<void>(job);
#else
  if (!services_.notify) return;
  for (const auto stage : {Stage::kRecord, Stage::kTranscribe, Stage::kDiarize}) {
    if (!job.stages[static_cast<std::size_t>(stage)].interrupted) continue;
    try {
      if (internal::ClaimInterruptedAlert(job.id, ToCore(stage))) {
        services_.notify(FailureAlert(stage, job.id, job.name));
      }
    } catch (const std::exception& error) {
      std::cerr << "notification not delivered: " << error.what() << '\n';
    }
  }
#endif
}

void App::Recover(const std::string& job_id, bool launch) {
  auto job = tinto::jobs::LoadJob(job_id);
  if (!job) return;
  for (const auto stage : {Stage::kRecord, Stage::kTranscribe, Stage::kDiarize}) {
    const auto core_stage = ToCore(stage);
    if (job->stage(core_stage).state != tinto::JobState::kPending ||
        !tinto::jobs::LaunchedWorkerDied(job_id, core_stage)) {
      continue;
    }
    bool finished = false;
    tinto::jobs::UpdateJob(job_id, [&](tinto::Job& j) {
      const auto fail = [&](tinto::Stage which, const std::string& message) {
        return j.stage(which).state == tinto::JobState::kPending &&
               tinto::TransitionStage(j, which, tinto::JobState::kRunning) &&
               tinto::TransitionStage(j, which, tinto::JobState::kFailed, message);
      };
      // Checked again under the job lock: only one process finishes the stage.
      if (j.stage(core_stage).state != tinto::JobState::kPending ||
          !tinto::jobs::LaunchedWorkerDied(job_id, core_stage)) {
        return false;
      }
      finished = fail(core_stage, std::string("the ") + ToString(stage) +
                                      " worker stopped before it started");
      if (finished && stage == Stage::kRecord && internal::AutomaticProcessing(j)) {
        fail(tinto::Stage::kTranscribe, "no audio was recorded");
        fail(tinto::Stage::kDiarize, "no audio was recorded");
      }
      return finished;
    });
    if (finished) AlertStageEnd(job_id, stage);
    job = tinto::jobs::LoadJob(job_id);
    if (!job) return;
  }
  AlertInterrupted(internal::SummaryOf(*job));

  if (!internal::AutomaticProcessing(*job) || !tinto::jobs::RecordInterrupted(job_id)) return;
  job = tinto::jobs::LoadJob(job_id);  // the recorder's last watermark
  if (!job) return;
  if (job->committed_frames == 0) {
    // Nothing was saved, and there may be no readable audio.wav at all: there is nothing to
    // launch, and no automatic stage is left waiting.
    tinto::jobs::UpdateJob(job_id, [&](tinto::Job& j) {
      bool changed = false;
      for (const auto stage : {tinto::Stage::kTranscribe, tinto::Stage::kDiarize}) {
        // A transcription worker that is still there finishes, and launches diarization, itself.
        if (j.stage(stage).state != tinto::JobState::kPending ||
            tinto::jobs::HasLiveWorker(job_id, tinto::Stage::kTranscribe) ||
            tinto::jobs::HasLiveWorker(job_id, stage)) {
          continue;
        }
        changed = tinto::TransitionStage(j, stage, tinto::JobState::kRunning) &&
                  tinto::TransitionStage(j, stage, tinto::JobState::kFailed,
                                         "no audio was recorded");
      }
      return changed;
    });
    return;
  }
  if (!launch) return;
  StageRequest next;
  next.job_id = job_id;
  if (job->transcribe.state == tinto::JobState::kPending) {
    next.stage = Stage::kTranscribe;
  } else if (job->diarize.state == tinto::JobState::kPending &&
             internal::ReadyForAutomaticDiarization(*job) &&
             !tinto::jobs::IsStageWorkerAlive(job_id, tinto::Stage::kTranscribe)) {
    // A transcription worker that is still there launches diarization itself.
    next.stage = Stage::kDiarize;
    next.pending_only = true;
  } else {
    return;
  }
  const auto core_stage = ToCore(next.stage);
  bool claimed = false;
  // Under the job lock, so that two commands looking at once launch one worker.
  tinto::jobs::UpdateJob(job_id, [&](tinto::Job& j) {
    std::error_code ec;
    if (j.stage(core_stage).state == tinto::JobState::kPending &&
        !std::filesystem::exists(tinto::jobs::WorkerMarkerPath(job_id, core_stage), ec) &&
        !tinto::jobs::WasStageLaunched(job_id, core_stage) &&
        !tinto::jobs::IsStageWorkerAlive(job_id, core_stage)) {
      claimed = tinto::jobs::ClaimWorkerMarker(job_id, core_stage);
    }
    return false;
  });
  if (!claimed) return;
  const auto started = StartStage(next);
  ReportLaunchFailure(job_id, next.stage, started.outcome);
}

void App::ReportLaunchFailure(const std::string& job_id, Stage stage, const Outcome& outcome) {
  if (internal::ReportStageLaunchFailure(job_id, ToCore(stage), outcome)) {
    AlertStageEnd(job_id, stage);
  }
}

// Runs in the detached worker process (or in this one with --foreground).
StageResult App::RunWorker(const char* verb, const StageRequest& request,
                           const ResolvedModel& model) {
  StageResult result;
  result.job_id = request.job_id;
  const tinto::Stage stage = ToCore(request.stage);
  tinto::WorkerControl worker(tinto::jobs::StagePidPath(request.job_id, stage));
  tinto::jobs::MarkStageLaunched(request.job_id, stage);
  if (!worker.Acquire() || !worker.Publish()) {
    result.outcome = Failure("");
    return result;
  }
  const bool transcribe = request.stage == Stage::kTranscribe;
  RecordModel(request.job_id, transcribe ? "transcription" : "diarization",
              transcribe ? model.id
                         : services_.models->DiarizationModelId(ConfiguredDiarizationModel()));

  if (transcribe && std::string(verb) == "start") {
    // Re-running a finished stage creates a new versioned run: the stage state
    // restarts while the previous run's files stay untouched.
    auto lock = tinto::jobs::StageLock::TryAcquire(request.job_id, stage);
    if (!lock) {
      result.outcome = Failure("transcribe: the stage of job " + request.job_id +
                               " is locked by another worker");
      return result;
    }
    tinto::jobs::UpdateJob(request.job_id, [](tinto::Job& j) {
      if (j.transcribe.state != tinto::JobState::kComplete) return true;
      j.transcribe = tinto::StageStatus{};
      return true;
    });
  }
  if (!transcribe) {
    result = RunDiarizeWorker(*services_.models, request, worker);
    if (request.pending_only) {
      const auto current = tinto::jobs::LoadJob(request.job_id);
      if (current && internal::ReadyForAutomaticDiarization(*current)) {
        internal::ReportStageLaunchFailure(request.job_id, stage, result.outcome);
      }
    }
    return result;
  }

  result = RunTranscribeWorker(*services_.models, request, model, worker);
  const auto job = tinto::jobs::LoadJob(request.job_id);
  // The stage may have outlived a recorder that was killed; say so without waiting for a command.
  if (job) Recover(job->id, false);
  if (!job || !internal::AutomaticProcessing(*job)) return result;
  internal::ReportStageLaunchFailure(job->id, tinto::Stage::kTranscribe, result.outcome);
  if (result.outcome.ok() && internal::ReadyForAutomaticDiarization(*job) &&
      job->diarize.state == tinto::JobState::kPending) {
    StageRequest diarize;
    diarize.job_id = job->id;
    diarize.stage = Stage::kDiarize;
    diarize.pending_only = true;
    const auto next = StartStage(diarize);
    ReportLaunchFailure(job->id, Stage::kDiarize, next.outcome);
  }
  return result;
}

StageResult App::StartStage(const StageRequest& request, const Progress& progress) {
  return StartOrResume("start", request, progress);
}

StageResult App::ResumeStage(const StageRequest& request, const Progress& progress) {
  return StartOrResume("resume", request, progress);
}

StageResult App::StartOrResume(const char* verb_c, const StageRequest& request,
                               const Progress& progress) {
  const std::string verb = verb_c;
  StageResult result;
  result.job_id = request.job_id;
  std::string error;
  if (!CheckOptionsFit(request, error)) {
    result.outcome = Usage(verb + ": " + error);
    return result;
  }
  if (const auto gate = internal::ProfileGate(verb); !gate.ok()) {
    result.outcome = gate;
    return result;
  }
  const Stage stage = request.stage;
  const std::string stage_name = ToString(stage);
  auto job = FindJob(verb, request.job_id, error);
  if (job) {
    Recover(request.job_id, false);
    job = FindJob(verb, request.job_id, error);
  }
  if (!job) {
    result.outcome = Failure(error);
    return result;
  }

  const auto view = internal::ViewOf(*job, ToCore(stage));
  if (request.pending_only) {
    if (stage != Stage::kDiarize || verb != "start") {
      result.outcome = Usage("--pending-only applies only to starting diarization");
      return result;
    }
    if (view.state != "pending" || view.pid > 0) return result;
    if (!internal::ReadyForAutomaticDiarization(*job)) {
      result.outcome = Failure("diarize: automatic diarization requires complete recording and transcription");
      return result;
    }
  }
  const std::string prefix = verb + ": " + stage_name + " of job " + request.job_id;
  const auto fail = [&](std::string message) {
    result.outcome = Failure(std::move(message));
    return result;
  };
  if (view.pid > 0) {
    return fail(prefix + " is already running (PID " + std::to_string(view.pid) + ")");
  }
  if (job->audio_deleted) {
    return fail(prefix + ": the audio of this job was deleted; bring it back with 'tinto restore " +
                request.job_id + " audio' (kept 15 days)");
  }
  const bool is_start = verb == "start";
  if (stage == Stage::kRecord) {
    if (!is_start) {
      return fail(prefix + " cannot be resumed: audio is written once; record a new job with "
                  "'tinto record'");
    }
    if (view.state != "pending") {
      return fail(prefix + " cannot start: its state is " + view.state +
                  "; record a new job with 'tinto record'");
    }
  } else if (is_start) {
    if (view.state != "pending" && view.state != "complete") {
      return fail(prefix + " is " + view.state + (view.interrupted ? " (interrupted)" : "") +
                  "; use 'tinto resume " + request.job_id + " --stage " + stage_name + "'");
    }
  } else if (view.state != "paused" && view.state != "failed") {
    return fail(prefix + " is " + view.state + " and cannot be resumed; use 'tinto start " +
                request.job_id + " --stage " + stage_name + "'");
  }

  // Check what the worker will need now, so a mistake shows up in this terminal.
  ResolvedModel model;
  if (stage == Stage::kTranscribe) {
    const auto configured = internal::StageConfig(request.model.value_or("")).transcription_model;
    if (!services_.models->ResolveTranscriptionModel(configured, model, error)) {
      return fail(prefix + ": " + error);
    }
  }
  if (stage == Stage::kDiarize && !services_.models->CheckDiarizationModels(error)) {
    return fail(prefix + ": " + error);
  }

  if (stage == Stage::kRecord) {
    RecordRequest record;
    record.foreground = request.foreground;
    record.job_id = request.job_id;
    if (request.source) {
      const auto source = ParseSource(*request.source);
      if (!source) {
        result.outcome = Usage(prefix + ": unknown source: " + *request.source);
        return result;
      }
      record.source = *source;
    }
    record.device = request.device.value_or("");
    if (const auto invalid = RecordOptionsError(record.source, record.device); !invalid.empty()) {
      result.outcome = Usage(prefix + ": " + invalid);
      return result;
    }
    const auto recorded = RecordJob(record, progress);
    result.outcome = recorded.outcome;
    result.launch = recorded.launch;
    result.worker_pid = recorded.worker_pid;
    result.log_path = recorded.log_path;
    result.recorded = recorded.recorded;
    return result;
  }

  if (!request.foreground) {
    tinto::paths::ensure_layout();
    std::string exe_error;
    const auto exe = internal::WorkerExecutable(services_.worker_executable, exe_error);
    if (exe.empty()) return fail(verb + " " + stage_name + ": " + exe_error);
    tinto::WorkerLaunch launch;
    launch.executable = exe;
    launch.args = {verb, request.job_id, "--stage", stage_name, "--foreground"};
    const auto add = [&](const char* option, const std::string& value) {
      launch.args.push_back(option);
      launch.args.push_back(value);
    };
    if (request.model) add("--model", *request.model);
    if (request.lang) add("--lang", *request.lang);
    if (request.threads) add("--threads", std::to_string(*request.threads));
    if (request.speakers) add("--speakers", std::to_string(*request.speakers));
    if (request.pending_only) launch.args.push_back("--pending-only");
    launch.log_path = tinto::paths::logs_dir() / (request.job_id + "-" + stage_name + ".log");
    launch.marker = tinto::jobs::WorkerMarkerPath(request.job_id, ToCore(stage));
    launch.ready = [&](std::int32_t pid) {
      return tinto::jobs::ReadStagePid(request.job_id, ToCore(stage)) == pid;
    };
    const auto started = tinto::LaunchWorker(launch);
    if (started.status == tinto::LaunchStatus::kFailed) {
      return fail(verb + " " + stage_name + ": " + started.error);
    }
    result.launch = started.status == tinto::LaunchStatus::kStarted ? LaunchState::kStarted
                                                                    : LaunchState::kStarting;
    result.worker_pid = started.pid;
    result.log_path = launch.log_path.string();
    return result;
  }
  result = RunWorker(verb_c, request, model);
  // Not reached by a worker that crashed: its marker stays.
  tinto::jobs::ReleaseWorkerMarker(request.job_id, ToCore(stage));
  if (!result.outcome.ok() || result.state == "complete") {
    AlertStageEnd(request.job_id, request.stage);
  }
  return result;
}

}  // namespace tinto::app

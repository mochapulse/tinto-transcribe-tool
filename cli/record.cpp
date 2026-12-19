#include "record.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>
#include <utility>

#include "json.hpp"
#include "tinto/config.hpp"
#include "tinto/daemon.hpp"
#include "tinto/gate.hpp"
#include "tinto/job.hpp"
#include "tinto/job_process.hpp"
#include "tinto/job_recorder.hpp"
#include "tinto/job_store.hpp"
#include "tinto/models.hpp"
#include "tinto/paths.hpp"
#include "tinto/pipeline.hpp"

namespace {

// On Windows the detached worker is a fresh process that re-runs `record
// --foreground`; the job created by the launching process travels in this
// variable so that only one job exists per recording.
constexpr const char* kJobEnv = "TINTO_RECORD_JOB";

const char* SourceName(tinto::CaptureSelection source) {
  switch (source) {
    case tinto::CaptureSelection::kInput: return "input";
    case tinto::CaptureSelection::kSystem: return "system";
    case tinto::CaptureSelection::kBoth: return "both";
    default: return "default";
  }
}

// Test-only recorder: a steady stream of synthetic speech instead of a microphone.
int RunFakeRecording(const std::string& job_id, tinto::WorkerControl& worker) {
  const auto wall_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();
  tinto::JobRecorder recorder(job_id, static_cast<std::int64_t>(wall_ms));
  recorder.set_commit_interval(std::chrono::milliseconds(100));
  if (!recorder.Open()) {
    std::cerr << "record: " << recorder.error() << "\n";
    return 1;
  }
  if (!worker.Publish()) {
    recorder.Close(tinto::JobState::kFailed, "worker could not publish itself");
    return 1;
  }
  double clock = 0.0;
  while (!worker.StopRequested()) {
    tinto::SpeechSegment segment{clock, clock + 0.1, std::vector<float>(1600, 0.5f)};
    clock += 0.1;
    if (!recorder.AddSegment(segment) || !recorder.Tick(std::chrono::steady_clock::now())) {
      recorder.Close(tinto::JobState::kFailed, recorder.error());
      return 1;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  recorder.Close(tinto::JobState::kComplete);
  std::cout << "record: shutting down\n";
  return 0;
}

int RecordJob(const RecordOptions& options, const std::string& existing_id) {
  tinto::paths::ensure_layout();

  const auto existing_pid = tinto::ReadPid();
  if (existing_pid > 0 && tinto::IsProcessAlive(existing_pid)) {
    std::cerr << "record: another recording is already running (PID " << existing_pid << ")\n";
    return 1;
  }

  const bool fake = FakeBackends();
  tinto::Pipeline::ModelPaths model_paths;
  if (!fake) {
    // Recording keeps speech only, so the VAD model is always needed.
    model_paths.vad_model = tinto::FindVadModel();
    if (model_paths.vad_model.empty()) {
      std::cerr << "record: no VAD model found in " << tinto::paths::models_dir().string()
                << "\n";
      return 1;
    }
  }

  // Create the job before detaching so its ID reaches this terminal.
  tinto::Job job;
  const std::string inherited = TakeEnv(kJobEnv);
  const std::string adopt_id = !existing_id.empty() ? existing_id
                               : options.foreground  ? inherited
                                                     : std::string();
  bool adopted = false;
  if (!adopt_id.empty()) {
    if (auto existing = tinto::jobs::LoadJob(adopt_id);
        existing && existing->record.state == tinto::JobState::kPending) {
      job = *existing;
      adopted = true;
    } else if (!existing_id.empty()) {
      std::cerr << "record: job " << existing_id << " is missing or its record stage is not pending\n";
      return 1;
    }
  }
  if (!adopted) {
    job.config_snapshot = nlohmann::json{{"source", SourceName(options.source)}}.dump();
    if (!tinto::jobs::CreateJob(job)) {
      std::cerr << "record: cannot create a job under " << tinto::jobs::JobsDir().string()
                << "\n";
      return 1;
    }
    std::cout << "record: job " << job.id << "\n" << std::flush;
  }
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

  if (!options.foreground) {
    const auto log = tinto::paths::logs_dir() / "tinto.log";
    SetEnv(kJobEnv, job.id);
    const auto result = tinto::Daemonize(log);
    if (result == tinto::DaemonizeResult::kParent) return 0;
    if (result == tinto::DaemonizeResult::kError) {
      drop_unstarted_job();
      return 1;
    }
  }

  tinto::WorkerControl worker;
  if (!worker.Acquire()) {
    drop_unstarted_job();
    return 1;
  }
  tinto::jobs::StagePidFile stage_pid(job.id, tinto::Stage::kRecord);
  if (fake) {
    const int code = RunFakeRecording(job.id, worker);
    if (code != 0) drop_unstarted_job();
    return code;
  }

  tinto::Config cfg = tinto::DefaultConfig();
  cfg.mode = tinto::Mode::kRecordOnly;  // capture and gate only; no transcription
  cfg.source = options.source;
  cfg.device = options.device;
  cfg.foreground = options.foreground;
  tinto::Pipeline pipeline(cfg, std::move(model_paths));
  pipeline.SetJobId(job.id);
  if (!pipeline.Start() || !worker.Publish()) {
    drop_unstarted_job();
    return 1;
  }

  pipeline.Run([&worker] { return worker.StopRequested(); },
               [&worker] { return worker.CancelRequested(); });

  std::cout << "record: shutting down\n";
  return 0;
}

}  // namespace

std::string TakeEnv(const char* name) {
  std::string value;
#ifdef _WIN32
  char* buffer = nullptr;
  std::size_t size = 0;
  if (_dupenv_s(&buffer, &size, name) == 0 && buffer) value = buffer;
  free(buffer);
  _putenv_s(name, "");
#else
  if (const char* v = std::getenv(name)) value = v;
  unsetenv(name);
#endif
  return value;
}

void SetEnv(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

bool FakeBackends() {
  const char* value = std::getenv("TINTO_TEST_FAKE_BACKENDS");
  return value != nullptr && std::string(value) == "1";
}

bool ParseRecordOptions(const std::vector<std::string>& args, RecordOptions& options,
                        std::string& error) {
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    auto next = [&](std::string& dst) -> bool {
      if (i + 1 >= args.size()) {
        error = "missing value for " + a;
        return false;
      }
      dst = args[++i];
      return true;
    };
    if (a == "-f" || a == "--foreground") {
      options.foreground = true;
    } else if (a == "--device" || a == "-d") {
      if (!next(options.device)) return false;
    } else if (a == "--source" || a == "-s") {
      std::string value;
      if (!next(value)) return false;
      if (value == "input") options.source = tinto::CaptureSelection::kInput;
      else if (value == "system") options.source = tinto::CaptureSelection::kSystem;
      else if (value == "both") options.source = tinto::CaptureSelection::kBoth;
      else { error = "unknown source: " + value; return false; }
    } else if (a == "--mode" || a == "-m" || a == "--quality" || a == "-q" ||
               a == "--diarize" || a == "-D" || a == "--lang" || a == "-l" ||
               a == "--threads" || a == "-t" || a == "--out" || a == "-o") {
      error = "option " + a + " was removed: recording only captures speech into a job; "
              "run 'tinto start <id> --stage transcribe' or '--stage diarize' afterwards";
      return false;
    } else {
      error = "unknown option: " + a;
      return false;
    }
  }
  if (options.source == tinto::CaptureSelection::kSystem && !options.device.empty()) {
    error = "--device selects an input and cannot be used with --source system";
    return false;
  }
  return true;
}

int CmdRecord(const std::vector<std::string>& args) {
  RecordOptions options;
  std::string error;
  if (!ParseRecordOptions(args, options, error)) {
    std::cerr << "record: " << error << "\n";
    return 2;
  }
  return RecordJob(options, "");
}

int RunRecordStage(const RecordOptions& options, const std::string& job_id) {
  return RecordJob(options, job_id);
}

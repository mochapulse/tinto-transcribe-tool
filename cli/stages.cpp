#include "stages.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <thread>

#include "json.hpp"
#include "record.hpp"
#include "tinto/align.hpp"
#include "tinto/bench_table.hpp"
#include "tinto/config.hpp"
#include "tinto/daemon.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/job.hpp"
#include "tinto/job_process.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"
#include "tinto/models.hpp"
#include "tinto/paths.hpp"
#include "tinto/profile.hpp"
#include "tinto/transcribe_stage.hpp"
#include "tinto/transcriber.hpp"
#include "tinto/transcriber_factory.hpp"

namespace {

namespace fs = std::filesystem;
using tinto::JobState;
using tinto::Stage;

constexpr auto kStopWait = std::chrono::seconds(30);

// ---- Job and stage lookup ----------------------------------------------------

// IDs name a directory under jobs/, so only the characters NewJobId produces are
// accepted (no path separators or dots).
bool ValidId(const std::string& id) {
  return !id.empty() && id.size() <= 64 &&
         std::all_of(id.begin(), id.end(), [](unsigned char c) {
           return std::isalnum(c) || c == '-' || c == '_';
         });
}

std::optional<tinto::Job> FindJob(const std::string& command, const std::string& id) {
  auto job = ValidId(id) ? tinto::jobs::LoadJob(id) : std::nullopt;
  if (!job) std::cerr << command << ": job " << id << " not found\n";
  return job;
}

// A stage that job.json calls `running` while its worker process is gone was
// interrupted (crash, kill, reboot). It is reported as failed and can be resumed.
struct StageView {
  JobState state = JobState::kPending;
  double percent = 0.0;
  std::string error;
  bool interrupted = false;
  std::int32_t pid = 0;  // live worker, else 0
};

StageView ViewOf(const tinto::Job& job, Stage stage) {
  const auto& s = job.stage(stage);
  StageView v;
  v.state = s.state;
  v.percent = s.percent;
  v.error = s.error;
  if (s.state == JobState::kRunning) {
    if (tinto::jobs::IsStageWorkerAlive(job.id, stage)) {
      v.pid = tinto::jobs::ReadStagePid(job.id, stage);
    } else {
      v.state = JobState::kFailed;
      v.interrupted = true;
      v.error = "interrupted: the worker process is not running";
    }
  }
  return v;
}

std::string Percent(double percent, int decimals) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%.*f%%", decimals, percent);
  return buf;
}

std::string Cell(const StageView& v, Stage stage) {
  std::string text = tinto::ToString(v.state);
  if (v.interrupted) text += " (interrupted)";
  if (stage != Stage::kRecord && v.state != JobState::kPending) text += " " + Percent(v.percent, 0);
  return text;
}

// ---- jobs / status -------------------------------------------------------------

}  // namespace

int CmdJobs(const std::vector<std::string>& args) {
  if (!args.empty()) {
    std::cerr << "jobs: unexpected argument; see 'tinto help jobs'\n";
    return 2;
  }
  const auto ids = tinto::jobs::ListJobIds();
  if (ids.empty()) {
    std::cout << "jobs: no jobs\n";
    return 0;
  }
  std::vector<std::vector<std::string>> rows = {{"ID", "CREATED", "RECORD", "TRANSCRIBE", "DIARIZE"}};
  for (const auto& id : ids) {
    const auto job = tinto::jobs::LoadJob(id);
    if (!job) {
      rows.push_back({id, "?", "invalid job.json", "", ""});
      continue;
    }
    rows.push_back({id, job->created, Cell(ViewOf(*job, Stage::kRecord), Stage::kRecord),
                    Cell(ViewOf(*job, Stage::kTranscribe), Stage::kTranscribe),
                    Cell(ViewOf(*job, Stage::kDiarize), Stage::kDiarize)});
  }
  std::vector<std::size_t> width(5, 0);
  for (const auto& row : rows) {
    for (std::size_t i = 0; i < 5; ++i) width[i] = std::max(width[i], row[i].size());
  }
  for (const auto& row : rows) {
    std::string line;
    for (std::size_t i = 0; i < 5; ++i) {
      line += row[i];
      if (i + 1 < 5) line += std::string(width[i] - row[i].size() + 2, ' ');
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    std::cout << line << "\n";
  }
  return 0;
}

int CmdStatus(const std::vector<std::string>& args) {
  if (args.size() != 1 || args[0].rfind("-", 0) == 0) {
    std::cerr << "status: expected one job ID; see 'tinto help status'\n";
    return 2;
  }
  const auto job = FindJob("status", args[0]);
  if (!job) return 1;
  std::cout << "job " << job->id << "\n"
            << "  created   : " << job->created << "\n"
            << "  audio     : " << std::fixed << std::setprecision(1)
            << static_cast<double>(job->committed_frames) / 16000.0 << " s of speech committed\n";
  for (const Stage stage : tinto::kAllStages) {
    const auto v = ViewOf(*job, stage);
    std::string name = tinto::ToString(stage);
    name.resize(10, ' ');
    std::cout << "  " << name << ": " << tinto::ToString(v.state);
    if (stage != Stage::kRecord || v.state == JobState::kComplete) {
      std::cout << " " << Percent(v.percent, 1);
    }
    if (v.pid > 0) std::cout << " (PID " << v.pid << ")";
    if (stage == Stage::kTranscribe && !job->transcription_model.empty()) {
      std::cout << " model=" << job->transcription_model;
    }
    if (stage == Stage::kDiarize && !job->diarization_model.empty()) {
      std::cout << " model=" << job->diarization_model;
    }
    if (!v.error.empty()) std::cout << " - " << v.error;
    if (v.state == JobState::kFailed || v.state == JobState::kPaused) {
      if (stage != Stage::kRecord) {
        std::cout << " (resume: tinto resume " << job->id << " --stage " << tinto::ToString(stage)
                  << ")";
      }
    }
    std::cout << "\n";
  }
  return 0;
}

namespace {

// ---- Option parsing for start / resume / stop ----------------------------------

struct StageArgs {
  std::string id;
  std::optional<Stage> stage;
  bool foreground = false;
  std::string model;
  std::string lang;
  int threads = 0;
  int speakers = 0;
  std::vector<std::string> record_args;  // -s/-d forwarded to the record stage
  std::set<std::string> given;           // long names of the stage options used
};

bool PositiveInt(const std::string& text, int& out) {
  const auto* end = text.data() + text.size();
  const auto r = std::from_chars(text.data(), end, out);
  return r.ec == std::errc{} && r.ptr == end && out >= 1;
}

bool ParseStageArgs(const std::vector<std::string>& args, StageArgs& out, std::string& error) {
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    auto value = [&](std::string& dst) {
      if (i + 1 >= args.size()) {
        error = "missing value for " + a;
        return false;
      }
      dst = args[++i];
      return true;
    };
    std::string text;
    if (a == "--stage") {
      if (!value(text)) return false;
      out.stage = tinto::ParseStage(text);
      if (!out.stage) {
        error = "unknown stage '" + text + "' (use record, transcribe or diarize)";
        return false;
      }
    } else if (a == "-f" || a == "--foreground") {
      out.foreground = true;
    } else if (a == "--model") {
      if (!value(out.model)) return false;
      out.given.insert("--model");
    } else if (a == "--lang") {
      if (!value(out.lang)) return false;
      out.given.insert("--lang");
    } else if (a == "--threads") {
      if (!value(text)) return false;
      if (!PositiveInt(text, out.threads)) {
        error = "--threads must be a positive integer";
        return false;
      }
      out.given.insert("--threads");
    } else if (a == "--speakers") {
      if (!value(text)) return false;
      if (!PositiveInt(text, out.speakers)) {
        error = "--speakers must be a positive integer";
        return false;
      }
      out.given.insert("--speakers");
    } else if (a == "-s" || a == "--source" || a == "-d" || a == "--device") {
      if (!value(text)) return false;
      out.record_args.push_back(a);
      out.record_args.push_back(text);
      out.given.insert(a == "-s" || a == "--source" ? "--source" : "--device");
    } else if (!a.empty() && a[0] == '-') {
      error = "unknown option: " + a;
      return false;
    } else if (out.id.empty()) {
      out.id = a;
    } else {
      error = "unexpected argument: " + a;
      return false;
    }
  }
  if (out.id.empty()) {
    error = "missing job ID";
    return false;
  }
  if (!out.stage) {
    error = "missing --stage (record, transcribe or diarize)";
    return false;
  }
  return true;
}

// Options that make sense for one stage only.
bool CheckOptionsFit(const StageArgs& a, std::string& error) {
  static const std::vector<std::pair<std::string, std::set<Stage>>> kAllowed = {
      {"--model", {Stage::kTranscribe}},   {"--lang", {Stage::kTranscribe}},
      {"--threads", {Stage::kTranscribe, Stage::kDiarize}},
      {"--speakers", {Stage::kDiarize}},   {"--source", {Stage::kRecord}},
      {"--device", {Stage::kRecord}}};
  for (const auto& [option, stages] : kAllowed) {
    if (a.given.count(option) && !stages.count(*a.stage)) {
      error = option + " does not apply to the " + tinto::ToString(*a.stage) + " stage";
      return false;
    }
  }
  return true;
}

// ---- Backends -----------------------------------------------------------------

int EnvInt(const char* name, int fallback) {
  const char* v = std::getenv(name);
  if (v == nullptr || *v == '\0') return fallback;
  return std::atoi(v);
}

// Test-only (TINTO_TEST_FAKE_BACKENDS=1): deterministic stand-ins for the models.
class FakeTranscriber : public tinto::ITranscriber {
 public:
  explicit FakeTranscriber(std::string model) : model_(std::move(model)) {}
  tinto::Transcript Transcribe(const float*, std::size_t count, std::uint32_t,
                               const tinto::CancelTranscription& cancel) override {
    std::this_thread::sleep_for(std::chrono::milliseconds(EnvInt("TINTO_TEST_FAKE_DELAY_MS", 0)));
    tinto::Transcript t;
    if (cancel && cancel()) {
      t.interrupted = true;
      return t;
    }
    t.text = "[fake " + model_ + "] " + std::to_string(count) + " frames";
    return t;
  }

 private:
  std::string model_;
};

class FakeDiarizer : public tinto::IDiarizer {
 public:
  std::string ModelId() const override { return "fake-diarizer"; }
  bool SupportsIncremental() const override { return true; }
  std::optional<std::vector<tinto::SpeakerTurn>> Diarize(
      const std::vector<float>& samples, const std::function<bool(double)>& progress) override {
    if (!progress(50.0)) return std::nullopt;
    return std::vector<tinto::SpeakerTurn>{
        {0.0, static_cast<double>(samples.size()) / 16000.0, 0}};
  }
  std::vector<tinto::SpeakerTurn> Process(const std::vector<float>&, std::uint64_t from,
                                          std::uint64_t to, std::string&) override {
    std::this_thread::sleep_for(std::chrono::milliseconds(EnvInt("TINTO_TEST_FAKE_DELAY_MS", 0)));
    return {{static_cast<double>(from) / 16000.0, static_cast<double>(to) / 16000.0,
             static_cast<int>((from / 16000) % 2)}};
  }
};

#ifdef TINTO_WITH_WHISPER
// A model identifier names a size ("base", "small", "medium") or a Whisper
// large turbo variant; measured picks from the bench table carry the full id
// (for example "large-v3-turbo-q5_0" or "small-q5_1").
tinto::Quality ParseQuality(const std::string& name, bool& known) {
  known = true;
  if (name.find("turbo") != std::string::npos) return tinto::Quality::kTurbo;
  for (const auto& [prefix, quality] :
       {std::pair<const char*, tinto::Quality>{"base", tinto::Quality::kBase},
        {"small", tinto::Quality::kSmall},
        {"medium", tinto::Quality::kMedium}}) {
    if (name.rfind(prefix, 0) == 0) return quality;
  }
  known = false;
  return tinto::Quality::kSmall;
}
#endif

struct ResolvedModel {
  std::string path;
  std::string id;
};

// The model of a stage: --model overrides the profile's pick; with neither, the
// built-in default of the stage. Precedence: flag > profile > default.
tinto::Config StageConfig(const StageArgs& args) {
  tinto::Config cfg = tinto::DefaultConfig();
  cfg.transcription_model = args.model;
  if (const auto profile = tinto::ReadProfile()) tinto::MergeProfile(cfg, *profile);
  return cfg;
}

[[maybe_unused]] std::string TranscriptionModelId(const StageArgs& args) {
  const auto cfg = StageConfig(args);
  return cfg.transcription_model.empty() ? "small" : cfg.transcription_model;
}

std::string DiarizationModelId() {
  if (FakeBackends()) return "fake-diarizer";
  const auto cfg = StageConfig(StageArgs{});
  return cfg.diarization_model.empty() ? tinto::kBuiltinDiarizationModel : cfg.diarization_model;
}

// --model accepts a ggml file or a model identifier; the default is the
// profile's transcription model (the measured pick, plan T17).
bool ResolveTranscriptionModel(const StageArgs& args, ResolvedModel& out, std::string& error) {
  if (FakeBackends()) {
    const auto cfg = StageConfig(args);
    out.id = cfg.transcription_model.empty() ? "fake-model" : cfg.transcription_model;
    out.path = out.id;
    return true;
  }
#ifndef TINTO_WITH_WHISPER
  (void)args;
  (void)out;
  error = "this build has no Whisper support";
  return false;
#else
  const std::string wanted = TranscriptionModelId(args);
  std::error_code ec;
  if (fs::is_regular_file(wanted, ec)) {
    out.path = wanted;
  } else {
    bool known = false;
    const auto quality = ParseQuality(wanted, known);
    if (!known) {
      error = "unknown model '" + wanted + "' (use base, small, medium, turbo or a ggml file)";
      return false;
    }
    out.path = tinto::FindAsrModel(quality);
    if (out.path.empty()) {
      error = "no " + wanted + " model found in " + tinto::paths::models_dir().string() +
              "; run 'tinto init'";
      return false;
    }
  }
  out.id = fs::path(out.path).stem().string();
  return true;
#endif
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

fs::path DiarizationModels() { return tinto::paths::models_dir() / "diarization"; }

bool CheckDiarizationModels(std::string& error) {
  if (FakeBackends()) return true;
#ifndef TINTO_WITH_DIARIZATION
  error = "this build has no speaker diarization support";
  return false;
#else
  for (const char* name : {"segmentation.int8.onnx", "embedding.onnx"}) {
    std::error_code ec;
    if (!fs::is_regular_file(DiarizationModels() / name, ec)) {
      error = "speaker model " + (DiarizationModels() / name).string() + " is missing; run 'tinto init'";
      return false;
    }
  }
  return true;
#endif
}

// ---- Workers -------------------------------------------------------------------

int RunTranscribeWorker(const StageArgs& args, const ResolvedModel& model,
                        tinto::WorkerControl& worker) {
  std::unique_ptr<tinto::ITranscriber> transcriber;
  const auto profile = tinto::ReadProfile();
  const std::string lang = !args.lang.empty() ? args.lang : (profile ? profile->lang : "es");
  const int threads =
      args.threads > 0 ? args.threads : (profile ? std::max(profile->threads_batch, 1) : 0);
  if (FakeBackends()) {
    transcriber = std::make_unique<FakeTranscriber>(model.id);
  } else {
#ifdef TINTO_WITH_WHISPER
    transcriber = tinto::MakeWhisperTranscriber(model.path, lang, threads);
#endif
  }
  if (!transcriber) {
    std::cerr << "transcribe: no transcription backend in this build\n";
    return 1;
  }
  tinto::TranscribeOptions options;
  options.job_id = args.id;
  options.model_id = model.id;
  options.settings = nlohmann::json{{"lang", lang}, {"threads", threads}}.dump();
  options.cancel = [&worker] { return worker.StopRequested(); };
  if (FakeBackends()) {
    options.window_frames = 16000;
    options.poll_interval = std::chrono::milliseconds(50);
  }
  const auto result = tinto::RunTranscribeStage(*transcriber, options);
  std::cout << "transcribe: job " << args.id << " " << tinto::ToString(result.state)
            << " run=" << result.run_id << " progress=" << Percent(result.percent, 1) << "\n";
  if (result.state == JobState::kFailed) {
    std::cerr << "transcribe: " << result.error << "\n";
    return 1;
  }
  return 0;
}

int RunDiarizeWorker(const StageArgs& args, tinto::WorkerControl& worker) {
  std::unique_ptr<tinto::IDiarizer> diarizer;
  if (FakeBackends()) {
    diarizer = std::make_unique<FakeDiarizer>();
  } else {
    const auto profile = tinto::ReadProfile();
    const int threads =
        args.threads > 0 ? args.threads : (profile ? std::max(profile->threads_batch, 1) : 2);
    diarizer = tinto::MakeSherpaDiarizer(DiarizationModels(), threads, args.speakers);
  }
  if (!diarizer) {
    std::cerr << "diarize: this build has no speaker diarization support\n";
    return 1;
  }
  tinto::DiarizeOptions options;
  options.cancel = [&worker] { return worker.StopRequested(); };
  if (FakeBackends()) options.chunk_frames = 16000;
  const auto result = tinto::RunDiarizeStage(args.id, *diarizer, options);
  const auto state = result.ok ? JobState::kComplete : result.state;
  std::cout << "diarize: job " << args.id << " " << tinto::ToString(state)
            << " run=" << result.run_id << "\n";
  if (!result.ok && result.state != JobState::kPaused) {
    std::cerr << "diarize: " << result.error << "\n";
    return 1;
  }
  return 0;
}

// Runs in the detached worker process (or in this one with --foreground).
int RunStageWorker(const char* verb, const StageArgs& args, const ResolvedModel& model) {
  const Stage stage = *args.stage;
  tinto::WorkerControl worker(tinto::jobs::StagePidPath(args.id, stage));
  if (!worker.Acquire() || !worker.Publish()) return 1;
  RecordModel(args.id, stage == Stage::kTranscribe ? "transcription" : "diarization",
              stage == Stage::kTranscribe ? model.id : DiarizationModelId());

  if (stage == Stage::kTranscribe && std::string(verb) == "start") {
    // Re-running a finished stage creates a new versioned run: the stage state
    // restarts while the previous run's files stay untouched.
    auto lock = tinto::jobs::StageLock::TryAcquire(args.id, stage);
    if (!lock) {
      std::cerr << "transcribe: the stage of job " << args.id << " is locked by another worker\n";
      return 1;
    }
    tinto::jobs::UpdateJob(args.id, [](tinto::Job& j) {
      if (j.transcribe.state != JobState::kComplete) return true;
      j.transcribe = tinto::StageStatus{};
      return true;
    });
  }
  return stage == Stage::kTranscribe ? RunTranscribeWorker(args, model, worker)
                                     : RunDiarizeWorker(args, worker);
}

// ---- start / resume ------------------------------------------------------------

int StartOrResume(const std::string& verb, const std::vector<std::string>& raw) {
  StageArgs args;
  std::string error;
  if (!ParseStageArgs(raw, args, error) || !CheckOptionsFit(args, error)) {
    std::cerr << verb << ": " << error << "\n";
    return 2;
  }
  const Stage stage = *args.stage;
  const std::string stage_name = tinto::ToString(stage);
  const auto job = FindJob(verb, args.id);
  if (!job) return 1;

  const auto view = ViewOf(*job, stage);
  const std::string prefix = verb + ": " + stage_name + " of job " + args.id;
  if (view.pid > 0) {
    std::cerr << prefix << " is already running (PID " << view.pid << ")\n";
    return 1;
  }
  const bool is_start = verb == "start";
  if (stage == Stage::kRecord) {
    if (!is_start) {
      std::cerr << prefix << " cannot be resumed: audio is written once; record a new job with "
                << "'tinto record'\n";
      return 1;
    }
    if (view.state != JobState::kPending) {
      std::cerr << prefix << " cannot start: its state is " << tinto::ToString(view.state)
                << "; record a new job with 'tinto record'\n";
      return 1;
    }
  } else if (is_start) {
    if (view.state != JobState::kPending && view.state != JobState::kComplete) {
      std::cerr << prefix << " is " << tinto::ToString(view.state)
                << (view.interrupted ? " (interrupted)" : "") << "; use 'tinto resume "
                << args.id << " --stage " << stage_name << "'\n";
      return 1;
    }
  } else if (view.state != JobState::kPaused && view.state != JobState::kFailed) {
    std::cerr << prefix << " is " << tinto::ToString(view.state)
              << " and cannot be resumed; use 'tinto start " << args.id << " --stage "
              << stage_name << "'\n";
    return 1;
  }

  // Check what the worker will need now, so a mistake shows up in this terminal.
  ResolvedModel model;
  if (stage == Stage::kTranscribe && !ResolveTranscriptionModel(args, model, error)) {
    std::cerr << prefix << ": " << error << "\n";
    return 1;
  }
  if (stage == Stage::kDiarize && !CheckDiarizationModels(error)) {
    std::cerr << prefix << ": " << error << "\n";
    return 1;
  }

  if (stage == Stage::kRecord) {
    RecordOptions options;
    if (!ParseRecordOptions(args.record_args, options, error)) {
      std::cerr << prefix << ": " << error << "\n";
      return 2;
    }
    options.foreground = args.foreground;
    return RunRecordStage(options, args.id);
  }

  if (!args.foreground) {
    tinto::paths::ensure_layout();
    const auto log = tinto::paths::logs_dir() / (args.id + "-" + stage_name + ".log");
    const auto result = tinto::Daemonize(
        log, verb + " " + stage_name, [&](std::int32_t pid) {
          return tinto::jobs::ReadStagePid(args.id, stage) == pid;
        });
    if (result == tinto::DaemonizeResult::kParent) return 0;
    if (result == tinto::DaemonizeResult::kError) return 1;
  }
  return RunStageWorker(verb.c_str(), args, model);
}

}  // namespace

int CmdStart(const std::vector<std::string>& args) { return StartOrResume("start", args); }
int CmdResume(const std::vector<std::string>& args) { return StartOrResume("resume", args); }

int CmdStop(const std::vector<std::string>& raw) {
  StageArgs args;
  std::string error;
  if (!ParseStageArgs(raw, args, error)) {
    std::cerr << "stop: " << error << "\n";
    return 2;
  }
  if (!args.given.empty() || args.foreground) {
    std::cerr << "stop: only a job ID and --stage are accepted\n";
    return 2;
  }
  const Stage stage = *args.stage;
  const std::string stage_name = tinto::ToString(stage);
  const auto job = FindJob("stop", args.id);
  if (!job) return 1;

  const std::string prefix = "stop: " + stage_name + " of job " + args.id;
  if (!tinto::jobs::IsStageWorkerAlive(args.id, stage)) {
    const auto view = ViewOf(*job, stage);
    std::cerr << prefix << " is not running (state: " << tinto::ToString(view.state)
              << (view.interrupted ? ", interrupted" : "") << ")\n";
    return 1;
  }
  // Only this stage's worker is signalled; the other stages are not touched.
  if (!tinto::jobs::RequestStageStop(args.id, stage)) return 1;
  if (!tinto::jobs::WaitStageWorkerExit(args.id, stage, kStopWait)) {
    std::cerr << prefix << " did not stop within " << kStopWait.count() << " seconds\n";
    return 1;
  }
  const auto after = tinto::jobs::LoadJob(args.id);
  std::cout << prefix << " stopped (state: "
            << (after ? tinto::ToString(after->stage(stage).state) : "unknown") << ")\n";
  return 0;
}

int CmdAlign(const std::vector<std::string>& args) {
  std::string id;
  std::string transcribe_run;
  std::string diarize_run;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    if (a == "--transcribe-run" || a == "--diarize-run") {
      if (i + 1 >= args.size()) {
        std::cerr << "align: missing value for " << a << "\n";
        return 2;
      }
      (a == "--transcribe-run" ? transcribe_run : diarize_run) = args[++i];
    } else if (!a.empty() && a[0] == '-') {
      std::cerr << "align: unknown option: " << a << "\n";
      return 2;
    } else if (id.empty()) {
      id = a;
    } else {
      std::cerr << "align: unexpected argument: " << a << "\n";
      return 2;
    }
  }
  if (id.empty()) {
    std::cerr << "align: missing job ID\n";
    return 2;
  }
  if (!FindJob("align", id)) return 1;
  const auto result = tinto::AlignJob(id, transcribe_run, diarize_run);
  if (!result.ok) {
    std::cerr << "align: " << result.error << "\n";
    return 1;
  }
  std::cout << "align: job " << id << ": " << result.speakers << " speaker(s), "
            << result.labeled_segments << " labeled segment(s)"
            << (result.changed ? "" : " (already up to date)") << "\n"
            << "align: " << result.aligned_path << "\n";
  return 0;
}

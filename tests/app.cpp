// Application layer: JSON round trips of the request structs, the JSON form of results, and
// the unsupported job format-version ERROR (with its removal command).
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "fake_services.hpp"
#include "json.hpp"
#include "tinto/paths.hpp"
#include "tinto/app/app.hpp"
#include "tinto/app/audio_import.hpp"
#include "tinto/app/serialization.hpp"
#include "tinto/job_store.hpp"
#include "tinto/capture.hpp"
#include "tinto/storage.hpp"

namespace fs = std::filesystem;
using namespace tinto::app;

static int g_failures = 0;
#define CHECK(cond)                                                                \
  do {                                                                             \
    if (!(cond)) {                                                                 \
      std::cerr << "FAIL: " << #cond << " (line " << __LINE__ << ")\n";           \
      ++g_failures;                                                                \
    }                                                                              \
  } while (0)

template <typename T>
static void RoundTrip(const T& request, const char* name) {
  const std::string first = ToJson(request);
  T parsed;
  std::string error;
  const bool ok = FromJson(first, parsed, error);
  if (!ok) std::cerr << name << ": " << error << "\n";
  CHECK(ok);
  CHECK(ToJson(parsed) == first);
  if (ToJson(parsed) != first) std::cerr << name << ": " << first << " vs " << ToJson(parsed) << "\n";
}

template <typename T>
static void RejectsUnknownField(const char* name) {
  T parsed;
  std::string error;
  CHECK(!FromJson("{\"no_such_field\": 1}", parsed, error));
  CHECK(!error.empty());
  if (error.empty()) std::cerr << name << ": no error text\n";
}

static void TestRequests() {
  StatusRequest status;
  status.job_id = "job-1";
  RoundTrip(status, "status");

  RecordRequest record;
  record.source = Source::kBoth;
  record.device = "mic";
  record.foreground = true;
  record.job_id = "job-2";
  RoundTrip(record, "record");
  record.name = "Reunión 会議";
  RoundTrip(record, "record-named");

  RenameRequest rename;
  rename.job_id = "job-6";
  rename.name = "Planning";
  RoundTrip(rename, "rename");
  RoundTrip(DeleteRequest{"job-7", DeleteTarget::kJob}, "delete job");
  RoundTrip(DeleteRequest{"job-7", DeleteTarget::kAudio}, "delete audio");
  RoundTrip(RestoreRequest{"job-7", std::nullopt}, "restore newest");
  RoundTrip(RestoreRequest{"job-7", DeleteTarget::kTranscript}, "restore transcript");
  RoundTrip(RestoreRequest{"job-7", std::nullopt, "entry-1"}, "restore entry");

  StageRequest stage;
  stage.job_id = "job-3";
  stage.stage = Stage::kDiarize;
  stage.foreground = true;
  stage.model = "base";
  stage.lang = "es";
  stage.threads = 3;
  stage.speakers = 2;
  stage.source = "system";
  stage.device = "dev";
  RoundTrip(stage, "stage");
  RoundTrip(StageRequest{}, "stage-defaults");

  StopRequest stop;
  stop.job_id = "job-4";
  stop.stage = Stage::kRecord;
  RoundTrip(stop, "stop");

  AlignRequest align;
  align.job_id = "job-5";
  align.transcribe_run = "t1";
  align.diarize_run = "d2";
  RoundTrip(align, "align");

  SetupRequest setup;
  setup.calibrate_only = true;
  setup.skip_models = true;
  setup.lazy = true;
  setup.verify = true;
  setup.clip = "clip.wav";
  RoundTrip(setup, "setup");

  HealthRequest health;
  health.detailed = true;
  RoundTrip(health, "health");

  // A missing optional field keeps its default.
  StageRequest partial;
  std::string error;
  CHECK(FromJson("{\"job_id\": \"x\"}", partial, error));
  CHECK(partial.job_id == "x");
  CHECK(!partial.model.has_value());
  CHECK(!partial.foreground);

  RejectsUnknownField<StatusRequest>("status");
  RejectsUnknownField<RecordRequest>("record");
  RejectsUnknownField<StageRequest>("stage");
  RejectsUnknownField<StopRequest>("stop");
  RejectsUnknownField<AlignRequest>("align");
  RejectsUnknownField<SetupRequest>("setup");
  RejectsUnknownField<HealthRequest>("health");
  RejectsUnknownField<RenameRequest>("rename");
  RejectsUnknownField<DeleteRequest>("delete");
  RejectsUnknownField<RestoreRequest>("restore");

  // A mistyped field fails with an error.
  StopRequest mistyped;
  CHECK(!FromJson("{\"job_id\": 7}", mistyped, error));
  CHECK(!FromJson("not json", mistyped, error));
}

static void TestResults() {
  using nlohmann::json;
  Outcome failed = Failure("start: job x not found");
  const auto o = json::parse(ToJson(failed));
  CHECK(o.is_object());
  CHECK(o.dump().find("start: job x not found") != std::string::npos);

  StageResult stage;
  stage.launch = LaunchState::kStarted;
  stage.worker_pid = 42;
  stage.run_id = "run-1";
  stage.job_id = "job-9";
  const auto s = json::parse(ToJson(stage));
  CHECK(s.dump().find("run-1") != std::string::npos);
  CHECK(s.dump().find("42") != std::string::npos);

  JobsResult jobs;
  JobSummary summary;
  summary.id = "job-a";
  summary.stage(Stage::kTranscribe).state = "running";
  summary.stage(Stage::kTranscribe).percent = 12.5;
  jobs.jobs.push_back(summary);
  const auto j = json::parse(ToJson(jobs));
  CHECK(j.dump().find("job-a") != std::string::npos);
  CHECK(j.dump().find("12.5") != std::string::npos);

  const auto h = json::parse(ToJson(HealthResult{}));
  CHECK(h.is_object());
  CHECK(json::parse(ToJson(StatusResult{})).is_object());
  CHECK(json::parse(ToJson(RecordResult{})).is_object());
  CHECK(json::parse(ToJson(StopResult{})).is_object());
  CHECK(json::parse(ToJson(AlignResult{})).is_object());
  CHECK(json::parse(ToJson(SetupResult{})).is_object());
  CHECK(json::parse(ToJson(RenameResult{})).is_object());
}

static void TestUnsupportedFormat(const fs::path& home) {
  fs::remove_all(home);
  fs::create_directories(home);
#ifdef _WIN32
  _putenv_s("TINTO_HOME", home.string().c_str());
#else
  setenv("TINTO_HOME", home.c_str(), 1);
#endif
  tinto::Job job;
  CHECK(tinto::jobs::CreateJob(job));
  // Rewrite job.json with a format version this build does not read.
  {
    std::ifstream in(tinto::jobs::JobFile(job.id), std::ios::binary);
    auto doc = nlohmann::json::parse(in);
    in.close();
    doc["version"] = 999;
    std::ofstream out(tinto::jobs::JobFile(job.id), std::ios::binary | std::ios::trunc);
    out << doc.dump();
  }
  auto services = tinto::testsupport::MakeFakeServices();
  services.cuda_probe = [] { return CudaCapability{true, "test device"}; };
  App app(services);
  SetupRequest setup;
  setup.skip_models = true;
  const auto configured = app.Setup(setup);
  CHECK(configured.cuda.available);
  CHECK(configured.cuda.reason == "test device");
  const auto health = app.Health({});
  CHECK(health.cuda.available);
  CHECK(nlohmann::json::parse(ToJson(health))["cuda"]["reason"] == "test device");
  CHECK(nlohmann::json::parse(ToJson(configured))["cuda"]["available"] == true);
  services.cuda_probe = [] { return CudaCapability{false, "test unavailable"}; };
  App unavailable(services);
  const auto setup_cpu = unavailable.Setup(setup);
  const auto health_cpu = unavailable.Health({});
  CHECK(!setup_cpu.cuda.available);
  CHECK(!health_cpu.cuda.available);
  CHECK(setup_cpu.cuda.reason == "test unavailable");
  CHECK(health_cpu.cuda.reason == setup_cpu.cuda.reason);
  CHECK(nlohmann::json::parse(ToJson(health_cpu))["cuda"]["available"] == false);
  CHECK(nlohmann::json::parse(ToJson(setup_cpu))["cuda"]["reason"] == "test unavailable");
  // A calibration that ends ok with a problem says so in the result, not only in its progress.
  // No bench table and lazy: nothing is measured or downloaded.
  {
    const auto set_table = [](const char* value) {
#ifdef _WIN32
      _putenv_s("TINTO_BENCH_TABLE", value);
#else
      setenv("TINTO_BENCH_TABLE", value, 1);
#endif
    };
    set_table("no-such-table.json");
    SetupRequest calibrate;
    calibrate.calibrate_only = true;
    calibrate.lazy = true;
    std::ostringstream log;
    int warned = 0;
    Progress progress;
    progress.log = &log;
    progress.warning = [&](const std::string&) { ++warned; };
    const auto result = unavailable.Setup(calibrate, progress);
    set_table("");
    CHECK(result.outcome.ok());
    CHECK(result.warnings.size() == 1 &&
          result.warnings[0].find("calibrate: the built-in default model was picked: ") == 0);
    CHECK(warned == 0);  // the command line prints what it always did
  }
  CHECK(configured.profile.transcription_model == setup_cpu.profile.transcription_model);
  // An install from before the float segmentation model has only the int8 file: it still
  // diarizes, so the new model is pending rather than a failure.
  if (health.diarization_built_in) {
    const auto segmentation = [&] {
      for (const auto& asset : app.Health({}).assets) {
        if (asset.name == "diarization/segmentation.onnx") return asset.label;
      }
      return std::string("absent");
    };
    CHECK(segmentation() == "missing");
    fs::create_directories(tinto::paths::models_dir() / "diarization");
    std::ofstream(tinto::paths::models_dir() / "diarization" / "segmentation.int8.onnx") << "int8";
    CHECK(segmentation() == "model pending (run tinto init)");
  }
  StatusRequest request;
  request.job_id = job.id;
  const auto result = app.Status(request);
  CHECK(!result.outcome.ok());
  const std::string& message = result.outcome.message;
  CHECK(message.find("ERROR") != std::string::npos);
  CHECK(message.find("unsupported job store format (999") != std::string::npos);
  CHECK(message.find("never migrates") != std::string::npos);
  CHECK(message.find("Remove it with:") != std::string::npos);
#ifdef _WIN32
  CHECK(message.find("rmdir /s /q") != std::string::npos);
#else
  CHECK(message.find("rm -rf '") != std::string::npos);
#endif
  CHECK(message.find(job.id) != std::string::npos);
  if (!message.empty()) std::cout << message << "\n";

  // A job that does not exist keeps the plain not-found text.
  StatusRequest missing;
  missing.job_id = "no-such-job";
  const auto gone = app.Status(missing);
  CHECK(!gone.outcome.ok());
  CHECK(gone.outcome.message.find("ERROR") == std::string::npos);
  CHECK(gone.outcome.message.find("not found") != std::string::npos);
}

// Records nothing; remembers the name the job had when capture was about to start.
class NameProbeRecorder : public IRecordBackend {
 public:
  bool Check(std::string&) override { return true; }
  bool Run(const RecordRun& run, std::string&) override {
    const auto job = tinto::jobs::LoadJob(run.job_id);
    seen = job ? job->name : "<no job>";
    return true;
  }
  std::string seen;
};

static void TestNames(const fs::path& home) {
  fs::remove_all(home);
  fs::create_directories(home);
#ifdef _WIN32
  _putenv_s("TINTO_HOME", home.string().c_str());
#else
  setenv("TINTO_HOME", home.c_str(), 1);
#endif
  auto services = tinto::testsupport::MakeFakeServices();
  auto probe = std::make_shared<NameProbeRecorder>();
  services.recorder = probe;
  App app(services);

  // A foreground recording has its name before capture starts.
  RecordRequest record;
  record.foreground = true;
  record.name = "Project meeting";
  const auto recorded = app.Record(record);
  CHECK(recorded.outcome.ok());
  CHECK(probe->seen == "Project meeting");
  CHECK(app.Status({recorded.job_id}).job.name == "Project meeting");

  // An unnamed recording gets the next default name; the named one above consumed no number.
  record.name.reset();
  const auto unnamed = app.Record(record);
  CHECK(unnamed.outcome.ok());
  CHECK(probe->seen == "Untitled_1");
  CHECK(app.Status({unnamed.job_id}).job.name == "Untitled_1");

  // An adopted pending job takes the requested name; without one it keeps its own.
  tinto::Job pending;
  CHECK(tinto::jobs::CreateJob(pending));
  record.job_id = pending.id;
  record.name = "Adopted";
  CHECK(app.Record(record).outcome.ok());
  CHECK(probe->seen == "Adopted");
  record.name.reset();
  CHECK(app.Record(record).outcome.ok());
  CHECK(probe->seen == "Adopted");

  // An adopted unnamed job is not a new one: it stays unnamed.
  tinto::Job bare;
  CHECK(tinto::jobs::CreateJob(bare));
  record.job_id = bare.id;
  CHECK(app.Record(record).outcome.ok());
  CHECK(probe->seen.empty());

  // An invalid name is a usage error that creates and records nothing.
  const auto before = app.ListJobs().jobs.size();
  probe->seen = "untouched";
  record.job_id.clear();
  for (const char* bad : {"", "  ", "a\nb", "\xff"}) {
    record.name = bad;
    const auto refused = app.Record(record);
    CHECK(refused.outcome.kind == ErrorKind::kUsage);
    CHECK(refused.job_id.empty());
  }
  CHECK(probe->seen == "untouched");
  CHECK(app.ListJobs().jobs.size() == before);

  // Rename changes the name only.
  const auto original = tinto::jobs::LoadJob(recorded.job_id);
  CHECK(original.has_value());
  const auto renamed = app.Rename({recorded.job_id, "Reunión 会議"});
  CHECK(renamed.outcome.ok());
  CHECK(renamed.job_id == recorded.job_id && renamed.name == "Reunión 会議");
  auto expected = *original;
  expected.name = "Reunión 会議";
  const auto after = tinto::jobs::LoadJob(recorded.job_id);
  CHECK(after && tinto::ToJson(*after) == tinto::ToJson(expected));

  CHECK(app.Rename({recorded.job_id, " "}).outcome.kind == ErrorKind::kUsage);
  CHECK(app.Rename({recorded.job_id, "\xff"}).outcome.kind == ErrorKind::kUsage);
  CHECK(app.Status({recorded.job_id}).job.name == "Reunión 会議");
  const auto missing = app.Rename({"no-such-job", "x"});
  CHECK(missing.outcome.kind == ErrorKind::kFailed);
  CHECK(missing.outcome.message == "rename: job no-such-job not found");
  CHECK(!fs::exists(tinto::jobs::JobDir("no-such-job")));

  // An audio import is named the same way, and the next number follows the recording's.
  const fs::path clip = home / "clip.wav";
  {
    tinto::WavWriter wav;
    CHECK(wav.Open(clip.string(), tinto::kCaptureSampleRate, 1));
    const std::vector<float> samples(tinto::kCaptureSampleRate, 0.0f);
    wav.Write(samples.data(), samples.size());
    wav.Commit();
    wav.Close();
  }
  ImportRequest import;
  import.wav = clip;
  const auto imported = ImportAudio(import);
  CHECK(imported.outcome.ok());
  CHECK(app.Status({imported.job_id}).job.name == "Untitled_2");

  // When no number can be reserved, the job is still created and recorded, unnamed.
  fs::remove(home / "untitled-counter");
  fs::create_directory(home / "untitled-counter");
  record.job_id.clear();
  record.name.reset();
  probe->seen = "untouched";
  const auto unnumbered = app.Record(record);
  CHECK(unnumbered.outcome.ok());
  CHECK(!unnumbered.job_id.empty());
  CHECK(probe->seen.empty());
  const auto unnumbered_import = ImportAudio(import);
  CHECK(unnumbered_import.outcome.ok());
  CHECK(app.Status({unnumbered_import.job_id}).job.name.empty());
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  TestRequests();
  TestResults();
  TestUnsupportedFormat(argv[1]);
  TestNames(std::string(argv[1]) + "-names");
  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "app tests passed\n";
  return 0;
}

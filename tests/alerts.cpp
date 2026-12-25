// Alerts on job completion and stage failure: the polling tracker of the tray, the workers'
// reports through real detached processes, and each failure path with stand-in services.
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <csignal>
#include <sys/types.h>
#include <sys/wait.h>
#endif

#include "fake_services.hpp"
#include "internal.hpp"
#include "tinto/app/alerts.hpp"
#include "tinto/app/app.hpp"
#include "tinto/job_recorder.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"

namespace fs = std::filesystem;
using namespace tinto::app;
using tinto::client::AlertTracker;

static int g_failures = 0;
#define CHECK(expr)                                                              \
  do {                                                                           \
    if (!(expr)) {                                                               \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " #expr "\n"; \
      ++g_failures;                                                              \
    }                                                                            \
  } while (0)

namespace {

void SetEnv(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

JobSummary Job(const std::string& id, const char* record, const char* transcribe,
               const char* diarize) {
  JobSummary job;
  job.id = id;
  job.created = "2026-12-24T10:00:00Z";
  const char* states[] = {record, transcribe, diarize};
  for (int i = 0; i < 3; ++i) {
    job.stages[static_cast<std::size_t>(i)].state = states[i];
    if (std::string(states[i]) == "running") job.stages[static_cast<std::size_t>(i)].pid = 42;
  }
  return job;
}

constexpr std::int64_t kStart = 1798106400;  // 2026-12-24T10:00:00Z

void TestTracker() {
  AlertTracker tracker;
  auto old_done = Job("old", "complete", "complete", "complete");
  auto old_failed = Job("broken", "complete", "failed", "pending");
  auto job = Job("a", "running", "running", "pending");
  job.name = "Planning";
  const auto look = [&](std::int64_t now_ms) {
    return tracker.Update({old_done, old_failed, job}, now_ms, kStart);
  };
  CHECK(look(0).empty());  // what was already there is not announced

  job = Job("a", "complete", "running", "pending");
  job.name = "Planning";
  CHECK(look(1000).empty());
  job.stages[1] = {};
  job.stages[1].state = "complete";
  CHECK(look(2000).empty());  // diarization is still to come
  job.stages[2].state = "complete";
  auto alerts = look(3000);
  CHECK(alerts.size() == 1 && alerts[0].title == "tinto: job complete" &&
        alerts[0].body == "Planning");
  CHECK(look(4000).empty());  // once

  // A failed stage is announced once, without its error text.
  job.stages[2] = {};
  job.stages[2].state = "failed";
  job.stages[2].error = "the words that were said";
  alerts = look(5000);
  CHECK(alerts.size() == 1 && alerts[0].title == "tinto: diarization failed" &&
        alerts[0].body == "Planning");
  CHECK(look(6000).empty());
  job.stages[2].state = "running";
  job.stages[2].pid = 7;
  CHECK(look(7000).empty());
  job.stages[2].state = "failed";  // it failed again after a resume
  CHECK(look(8000).size() == 1);

  // An interrupted worker is only announced once it stays that way.
  job.stages[2].state = "running";
  CHECK(look(9000).empty());
  job.stages[2].state = "failed";
  job.stages[2].interrupted = true;
  CHECK(look(10000).empty());
  CHECK(look(16000).size() == 1);
  CHECK(look(20000).empty());

  // Deleting and restoring a transcript completes the job again without any work.
  job = Job("a", "complete", "complete", "complete");
  CHECK(look(21000).size() == 1);
  job.stages[1].state = "pending";
  CHECK(look(22000).empty());
  job.stages[1].state = "complete";
  CHECK(look(23000).empty());

  // A job that appears later is announced only when it is newer than the first look.
  auto restored = Job("restored", "complete", "complete", "complete");
  restored.created = "2026-12-01T10:00:00Z";
  auto quick = Job("quick", "complete", "complete", "complete");
  quick.created = "2026-12-24T10:00:05Z";
  alerts = tracker.Update({old_done, old_failed, job, restored, quick}, 24000, kStart + 24);
  CHECK(alerts.size() == 1 && alerts[0].body == "Job quick");
}

std::vector<std::string> Lines(const fs::path& file) {
  std::vector<std::string> lines;
  std::ifstream in(file, std::ios::binary);
  for (std::string line; std::getline(in, line);) lines.push_back(line);
  return lines;
}

template <typename Done>
bool Wait(Done done) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
  while (!done()) {
    if (std::chrono::steady_clock::now() > deadline) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  return true;
}

// A whole automatic job run by detached workers reports its completion exactly once.
void TestWorkers(const fs::path& home, const fs::path& worker) {
  const auto file = home / "alerts.txt";
  SetEnv("TINTO_TEST_ALERTS", file.string());
  auto services = tinto::testsupport::MakeFakeServices();
  services.worker_executable = worker;
  App app(std::move(services));

  RecordRequest record;
  record.process = true;
  record.name = "Weekly sync";
  const auto recorded = app.Record(record);
  CHECK(recorded.outcome.ok());
  const auto id = recorded.job_id;
  const auto state = [&](Stage stage) { return app.Status({id}).job.stage(stage).state; };
  const auto idle = [&] {
    for (const auto& stage : app.Status({id}).job.stages) {
      if (stage.pid > 0) return false;
    }
    return true;
  };
  // The stage is "running" before any audio exists, and an empty recording cannot be processed.
  CHECK(Wait([&] { return app.Status({id}).committed_frames > 0; }));
  StopRequest stop;
  stop.job_id = id;
  stop.stage = Stage::kRecord;
  CHECK(app.StopStage(stop).outcome.ok());
  CHECK(Wait([&] { return state(Stage::kDiarize) == "complete" && !Lines(file).empty() && idle(); }));
  CHECK(Lines(file) == std::vector<std::string>{"tinto: job complete|Weekly sync"});

  // Reporting the same completion again says nothing.
  CHECK(!internal::ClaimCompletionAlert(id));
  // A new run completes the job anew.
  StageRequest again;
  again.job_id = id;
  again.stage = Stage::kDiarize;
  again.foreground = true;
  CHECK(app.StartStage(again).outcome.ok());
  CHECK(Lines(file).size() == 2);
  SetEnv("TINTO_TEST_ALERTS", "");
}

class ThrowingTranscriber : public tinto::ITranscriber {
 public:
  tinto::Transcript Transcribe(const float*, std::size_t, std::uint32_t,
                               const tinto::CancelTranscription&) override {
    throw std::runtime_error("secret words");
  }
};

class FailingModels : public IModelFactory {
 public:
  bool resolves = true;
  bool ResolveTranscriptionModel(const std::string&, ResolvedModel& out,
                                 std::string& error) override {
    if (!resolves) {
      error = "no model";
      return false;
    }
    out = {"model", "model"};
    return true;
  }
  std::unique_ptr<tinto::ITranscriber> MakeTranscriber(const ResolvedModel&, const std::string&,
                                                       int) override {
    return std::make_unique<ThrowingTranscriber>();
  }
  std::string DiarizationModelId(const std::string&) override { return "model"; }
  bool CheckDiarizationModels(std::string&) override { return true; }
  std::unique_ptr<tinto::IDiarizer> MakeDiarizer(int, int) override { return nullptr; }
};

// Writes one second of audio, then ends the record stage as asked.
class ShortRecorder : public IRecordBackend {
 public:
  explicit ShortRecorder(bool fail) : fail_(fail) {}
  bool Check(std::string&) override { return true; }
  bool Run(const RecordRun& run, std::string& error) override {
    tinto::JobRecorder recorder(run.job_id, 0);
    if (!recorder.Open()) return false;
    recorder.AddSegment({0.0, 1.0, std::vector<float>(16000, 0.1f)});
    recorder.Commit();
    if (run.ready) run.ready();
    recorder.Close(fail_ ? tinto::JobState::kFailed : tinto::JobState::kComplete,
                   fail_ ? "the microphone went away" : "");
    if (fail_) error = "the microphone went away";
    return !fail_;
  }

 private:
  bool fail_;
};

void TestFailures() {
  std::vector<std::string> alerts;
  Services services;
  auto models = std::make_shared<FailingModels>();
  services.models = models;
  services.recorder = std::make_shared<ShortRecorder>(true);
  services.notify = [&](const Alert& alert) { alerts.push_back(alert.title + '|' + alert.body); };

  RecordRequest record;
  record.foreground = true;
  record.name = "Lost";
  CHECK(!App(services).Record(record).outcome.ok());
  CHECK(alerts == std::vector<std::string>{"tinto: recording failed|Lost"});

  // A recording that completes while its transcription cannot be launched.
  alerts.clear();
  services.recorder = std::make_shared<ShortRecorder>(false);
  models->resolves = false;
  record.process = true;
  record.name = "Unlaunched";
  const auto unlaunched = App(services).Record(record);
  CHECK(unlaunched.outcome.ok() && unlaunched.recorded);
  CHECK(alerts == std::vector<std::string>{"tinto: transcription failed|Unlaunched"});

  // A transcription that fails in its worker, and again when resumed.
  alerts.clear();
  models->resolves = true;
  record.process = false;
  record.name = "Broken";
  App app(services);
  const auto recorded = app.Record(record);
  CHECK(recorded.outcome.ok() && alerts.empty());
  StageRequest stage;
  stage.job_id = recorded.job_id;
  stage.stage = Stage::kTranscribe;
  stage.foreground = true;
  CHECK(!app.StartStage(stage).outcome.ok());
  CHECK(alerts == std::vector<std::string>{"tinto: transcription failed|Broken"});
  CHECK(!app.ResumeStage(stage).outcome.ok());
  CHECK(alerts.size() == 2);
  // A refused command is not a stage failure.
  CHECK(!app.StartStage(stage).outcome.ok());
  CHECK(alerts.size() == 2);

  // Alert delivery that throws leaves the result as it was.
  services.notify = [](const Alert&) { throw std::runtime_error("no desktop"); };
  services.recorder = std::make_shared<ShortRecorder>(true);
  record.name = "Silent";
  const auto silent = App(services).Record(record);
  CHECK(!silent.outcome.ok());
  CHECK(silent.outcome.message == "record: the microphone went away");
}

#ifndef _WIN32
// A killed worker cannot report its failure: the next command that reads the job does, once.
void TestKilledWorker(const fs::path& worker) {
  std::vector<std::string> alerts;
  auto services = tinto::testsupport::MakeFakeServices();
  services.worker_executable = worker;
  services.recorder = std::make_shared<ShortRecorder>(false);
  services.notify = [&](const Alert& alert) { alerts.push_back(alert.title + '|' + alert.body); };
  App app(services);
  RecordRequest record;
  record.foreground = true;
  record.name = "Killed";
  const auto id = app.Record(record).job_id;

  SetEnv("TINTO_TEST_FAKE_DELAY_MS", "60000");  // the workers stay busy until killed
  StageRequest stage;
  stage.job_id = id;
  stage.stage = Stage::kTranscribe;
  const auto transcribe = [&] { return app.Status({id}).job.stage(Stage::kTranscribe); };
  const auto kill_worker = [&](const StageResult& started) {
    CHECK(started.outcome.ok());
    CHECK(Wait([&] {
      return transcribe().state == "running" && transcribe().pid == started.worker_pid;
    }));
    CHECK(alerts.empty());  // a live worker is not a failure
    CHECK(kill(started.worker_pid, SIGKILL) == 0);
    CHECK(waitpid(started.worker_pid, nullptr, 0) == started.worker_pid);
  };
  const std::vector<std::string> failed{"tinto: transcription failed|Killed"};

  kill_worker(app.StartStage(stage));
  CHECK(app.ListJobs().outcome.ok());
  CHECK(alerts == failed);
  CHECK(app.ListJobs().outcome.ok());
  CHECK(transcribe().interrupted);
  CHECK(App(services).ListJobs().outcome.ok());  // remembered on disk, not in this process
  CHECK(alerts == failed);

  // A resumed stage that is killed again is a new failure, noticed by `status` this time.
  alerts.clear();
  kill_worker(app.ResumeStage(stage));
  CHECK(transcribe().interrupted);
  CHECK(alerts == failed);
  app.Status({id});
  CHECK(alerts == failed);
  SetEnv("TINTO_TEST_FAKE_DELAY_MS", "");
}

// A killed recorder: the automatic stages process what was committed and end. The record worker
// is not collected here, as under a long-running `tinto serve`, so it stays a zombie.
void TestKilledRecorder(const fs::path& home, const fs::path& worker) {
  const auto file = home / "killed-alerts.txt";
  SetEnv("TINTO_TEST_ALERTS", file.string());
  auto services = tinto::testsupport::MakeFakeServices();
  services.worker_executable = worker;
  App app(std::move(services));
  RecordRequest record;
  record.process = true;
  record.name = "Crashed";
  const auto recorded = app.Record(record);
  CHECK(recorded.outcome.ok());
  const auto id = recorded.job_id;
  const auto state = [&](Stage stage) { return app.Status({id}).job.stage(stage); };
  CHECK(Wait([&] {
    return app.Status({id}).committed_frames > 0 && state(Stage::kTranscribe).pid > 0;
  }));
  CHECK(kill(recorded.worker_pid, SIGKILL) == 0);
  CHECK(Wait([&] {
    return state(Stage::kDiarize).state == "complete" && state(Stage::kDiarize).pid == 0;
  }));
  CHECK(state(Stage::kRecord).state == "failed" && state(Stage::kRecord).interrupted);
  CHECK(state(Stage::kRecord).pid == 0);
  CHECK(state(Stage::kTranscribe).state == "complete");
  StopRequest stop;
  stop.job_id = id;
  stop.stage = Stage::kRecord;
  CHECK(!app.StopStage(stop).outcome.ok());  // refused, not waited for
  CHECK(Wait([&] { return !Lines(file).empty(); }));
  CHECK(Lines(file) == std::vector<std::string>{"tinto: recording failed|Crashed"});
  CHECK(waitpid(recorded.worker_pid, nullptr, 0) == recorded.worker_pid);
  SetEnv("TINTO_TEST_ALERTS", "");
}
#endif

// Never writes audio: a recording stopped before anything was captured.
class SilentRecorder : public IRecordBackend {
 public:
  bool Check(std::string&) override { return true; }
  bool Run(const RecordRun& run, std::string&) override {
    tinto::JobRecorder recorder(run.job_id, 0);
    if (!recorder.Open()) return false;
    if (run.ready) run.ready();
    recorder.Close(tinto::JobState::kComplete);
    return true;
  }
};

// An automatic job without audio still ends: every stage reaches a final state.
void TestEmptyRecording(const fs::path& home, const fs::path& worker) {
  const auto file = home / "empty-alerts.txt";
  SetEnv("TINTO_TEST_ALERTS", file.string());
  auto services = tinto::testsupport::MakeFakeServices();
  services.worker_executable = worker;
  services.recorder = std::make_shared<SilentRecorder>();
  App app(std::move(services));
  RecordRequest record;
  record.foreground = true;
  record.process = true;
  record.name = "Silence";
  const auto recorded = app.Record(record);
  CHECK(recorded.outcome.ok());
  const auto id = recorded.job_id;
  CHECK(Wait([&] {
    for (const auto& stage : app.Status({id}).job.stages) {
      if (stage.pid > 0 || stage.state == "pending" || stage.state == "running") return false;
    }
    return !Lines(file).empty();
  }));
  const auto job = app.Status({id}).job;
  CHECK(app.Status({id}).committed_frames == 0);
  CHECK(job.stage(Stage::kRecord).state == "complete");
  CHECK(job.stage(Stage::kTranscribe).state == "complete");
  CHECK(job.stage(Stage::kDiarize).state == "failed" && !job.stage(Stage::kDiarize).interrupted);
  CHECK(Lines(file) == std::vector<std::string>{"tinto: diarization failed|Silence"});
  SetEnv("TINTO_TEST_ALERTS", "");
}

// A worker that dies early launches nothing and records nothing: the command that next reads the
// job finishes it. `jobs` is that command here.
void TestDeadWorkers(const fs::path& home, const fs::path& worker) {
  const auto file = home / "dead-alerts.txt";
  SetEnv("TINTO_TEST_ALERTS", file.string());
  auto services = tinto::testsupport::MakeFakeServices();
  services.worker_executable = worker;
  App app(std::move(services));
  const auto count = [&](const std::string& line) {
    const auto lines = Lines(file);
    return std::count(lines.begin(), lines.end(), line);
  };
  // Looks at the job the way `jobs` does, until no stage is pending or running.
  const auto settle = [&](const std::string& id) {
    return Wait([&] {
      for (const auto& job : app.ListJobs().jobs) {
        if (job.id != id) continue;
        for (const auto& stage : job.stages) {
          if (stage.pid > 0 || stage.state == "pending" || stage.state == "running") return false;
        }
        return true;
      }
      return false;
    });
  };
  const auto record = [&](const char* crash, const char* name) {
    SetEnv("TINTO_TEST_FAKE_CRASH", crash);
    RecordRequest request;
    request.process = true;
    request.name = name;
    return app.Record(request);
  };
  const auto state = [&](const std::string& id, Stage stage) {
    return app.Status({id}).job.stage(stage);
  };

  // While recording, before the automatic transcription was launched. (Windows may or may not
  // have seen the worker publish itself before it died.)
  auto id = record("record-audio", "Opening").job_id;
  CHECK(settle(id));
  CHECK(state(id, Stage::kRecord).interrupted);
  CHECK(state(id, Stage::kTranscribe).state == "complete");
  CHECK(state(id, Stage::kDiarize).state == "complete");
#ifndef _WIN32
  CHECK(count("tinto: recording failed|Opening") == 1);
#endif
  // A transcript the user deletes is not made again.
  DeleteRequest remove;
  remove.job_id = id;
  remove.target = DeleteTarget::kTranscript;
  // Refused while the last worker is still letting go of the job.
  CHECK(Wait([&] { return app.Delete(remove).outcome.ok(); }));
  CHECK(app.ListJobs().outcome.ok());
  CHECK(state(id, Stage::kTranscribe).state == "pending" && state(id, Stage::kTranscribe).pid == 0);

  // Before the recording started at all, at two points.
  for (const auto& [crash, name] : {std::pair{"record-run", "Starting"},
                                    std::pair{"record-check", "Checking"}}) {
    const auto recorded = record(crash, name);
    id = recorded.job_id;
#ifdef _WIN32
    // The launcher waits for the worker there: it reports the death and removes the job.
    CHECK(!recorded.outcome.ok());
    for (const auto& job : app.ListJobs().jobs) CHECK(job.id != id);
#else
    CHECK(settle(id));
    CHECK(state(id, Stage::kRecord).state == "failed");
    CHECK(state(id, Stage::kTranscribe).state == "failed");
    CHECK(state(id, Stage::kDiarize).state == "failed");
    CHECK(count(std::string("tinto: recording failed|") + name) == 1);
#endif
  }

  // Nothing was saved: there is nothing to process, so neither stage is launched or left pending.
  id = record("record-open", "Empty").job_id;
  CHECK(settle(id));
  CHECK(state(id, Stage::kRecord).interrupted);
  CHECK(state(id, Stage::kTranscribe).state == "failed");
  CHECK(state(id, Stage::kDiarize).state == "failed");
  // The same when the recorder died while opening: no audio.wav yet, or one without a header.
  for (const bool empty_file : {false, true}) {
    tinto::Job opening;
    opening.config_snapshot = R"({"auto_process":true})";
    CHECK(tinto::jobs::CreateJob(opening));
    CHECK(tinto::jobs::UpdateJob(opening.id, [](tinto::Job& j) {
      return tinto::TransitionStage(j, tinto::Stage::kRecord, tinto::JobState::kRunning);
    }));
    if (empty_file) std::ofstream(tinto::jobs::JobDir(opening.id) / "audio.wav");
    CHECK(settle(opening.id));
    CHECK(state(opening.id, Stage::kRecord).interrupted);
    CHECK(state(opening.id, Stage::kTranscribe).state == "failed");
    CHECK(state(opening.id, Stage::kDiarize).state == "failed");
  }

  // The same end when nobody was there to remove it: a marker that names no process.
  {
    tinto::Job orphan;
    orphan.config_snapshot = R"({"auto_process":true})";
    CHECK(tinto::jobs::CreateJob(orphan));
    CHECK(app.ListJobs().outcome.ok());
    CHECK(state(orphan.id, Stage::kRecord).state == "pending");  // never given to a worker
    std::ofstream(tinto::jobs::JobDir(orphan.id) / "record.worker") << "999999999\n";
    CHECK(app.ListJobs().outcome.ok());
    for (const auto stage : {Stage::kRecord, Stage::kTranscribe, Stage::kDiarize}) {
      CHECK(state(orphan.id, stage).state == "failed");
    }
  }

  // A worker that is only slow to start is left alone, looked at while it starts.
  SetEnv("TINTO_TEST_FAKE_CRASH", "");
  SetEnv("TINTO_TEST_FAKE_START_DELAY_MS", "1500");
  {
    auto watching_services = tinto::testsupport::MakeFakeServices();
    watching_services.worker_executable = worker;
    App watcher(std::move(watching_services));
    std::promise<std::string> created;
    Progress progress;
    progress.job_created = [&](const std::string& job) { created.set_value(job); };
    RecordRequest request;
    request.process = true;
    request.name = "Slow";
    auto launching = std::async(std::launch::async, [&] { return app.Record(request, progress); });
    id = created.get_future().get();
    for (int i = 0; i < 10; ++i) {
      CHECK(watcher.ListJobs().outcome.ok());
      const auto job = watcher.Status({id}).job;
      CHECK(job.stage(Stage::kRecord).state == "pending");
      CHECK(job.stage(Stage::kTranscribe).state == "pending");
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(launching.get().outcome.ok());
  }
  SetEnv("TINTO_TEST_FAKE_START_DELAY_MS", "");
  CHECK(Wait([&] { return app.Status({id}).committed_frames > 0; }));
  StopRequest stop;
  stop.job_id = id;
  stop.stage = Stage::kRecord;
  CHECK(app.StopStage(stop).outcome.ok());
  CHECK(settle(id));
  CHECK(state(id, Stage::kRecord).state == "complete");
  CHECK(state(id, Stage::kDiarize).state == "complete");

  // The transcription worker dies before its stage starts.
  id = record("model-load", "Loading").job_id;
  CHECK(Wait([&] { return app.Status({id}).committed_frames > 0; }));
  stop.job_id = id;
  CHECK(app.StopStage(stop).outcome.ok());
  CHECK(Wait([&] {
    app.ListJobs();
    return state(id, Stage::kTranscribe).state == "failed";
  }));
  CHECK(count("tinto: transcription failed|Loading") == 1);
  SetEnv("TINTO_TEST_FAKE_CRASH", "");
  SetEnv("TINTO_TEST_ALERTS", "");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const fs::path home = argv[1];
  std::error_code ec;
  fs::remove_all(home, ec);
  fs::create_directories(home);
  SetEnv("TINTO_HOME", home.string());
  TestTracker();
  TestWorkers(home, argv[2]);
  TestFailures();
  TestEmptyRecording(home, argv[2]);
  TestDeadWorkers(home, argv[2]);
#ifndef _WIN32
  TestKilledWorker(argv[2]);
  TestKilledRecorder(home, argv[2]);
#endif
  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  fs::remove_all(home, ec);
  std::cout << "alert tests passed\n";
  return 0;
}

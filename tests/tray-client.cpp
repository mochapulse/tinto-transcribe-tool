// The tray's client and job-state mapping: protocol handling against canned answers, and a whole
// recording lifecycle against `tinto serve` (in process, fake services, real detached workers).
#include <chrono>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "fake_services.hpp"
#include "tinto/app/client.hpp"
#include "tinto/app/job_view.hpp"
#include "tinto/app/serve.hpp"

namespace fs = std::filesystem;
using namespace tinto::client;
using tinto::app::JobSummary;

static int g_failures = 0;
#define CHECK(expr)                                                             \
  do {                                                                          \
    if (!(expr)) {                                                              \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " #expr "\n"; \
      ++g_failures;                                                             \
    }                                                                           \
  } while (0)

namespace {

struct CannedTransport : ITransport {
  std::deque<std::string> answers;
  std::vector<std::string> sent;
  bool WriteLine(const std::string& line) override {
    sent.push_back(line);
    return true;
  }
  bool ReadLine(std::string& line) override {
    if (answers.empty()) return false;
    line = answers.front();
    answers.pop_front();
    return true;
  }
};

// Runs each request line through the real server. A progress subscription is replayed, without
// its answer, in front of later requests: every line is a session of its own here.
struct ServeTransport : ITransport {
  tinto::app::App& app;
  std::string subscription;
  std::istringstream answer;
  explicit ServeTransport(tinto::app::App& a) : app(a) {}
  bool WriteLine(const std::string& line) override {
    std::istringstream in(subscription + line + "\n");
    std::ostringstream out;
    tinto::app::Serve(app, in, out);
    std::string text = out.str();
    if (!subscription.empty()) text.erase(0, text.find('\n') + 1);
    if (line.find(R"("method":"subscribe_progress")") != std::string::npos) {
      subscription = line + "\n";
    }
    answer = std::istringstream(text);
    return true;
  }
  bool ReadLine(std::string& line) override {
    return static_cast<bool>(std::getline(answer, line));
  }
};

void TestProtocolErrors() {
  CannedTransport transport;
  Client client(transport);
  transport.answers.push_back(
      R"({"jsonrpc":"2.0","id":1,"error":{"code":-32010,"message":"another version"}})");
  const auto mismatch = client.Handshake("0.0.0");
  CHECK(!mismatch.ok() && mismatch.message == "another version" && !client.broken());
  CHECK(transport.sent.at(0).find(R"("version":"0.0.0")") != std::string::npos);

  transport.answers.push_back(
      R"({"jsonrpc":"2.0","id":2,"result":{"outcome":{"ok":false,"message":"record: no profile"}}})");
  const auto refused = client.Record();
  CHECK(!refused.outcome.ok() && refused.outcome.message == "record: no profile");
  CHECK(!client.broken());
  CHECK(transport.sent.at(1).find(R"("process":true)") != std::string::npos);

  // Unknown and missing fields do not break parsing.
  transport.answers.push_back(
      R"({"jsonrpc":"2.0","id":3,"result":{"outcome":{"ok":true},"jobs":[{"id":"a","valid":true,"new":1},7]}})");
  const auto jobs = client.Jobs();
  CHECK(jobs.outcome.ok() && jobs.jobs.size() == 2 && jobs.jobs[0].id == "a");
  CHECK(!jobs.jobs[1].valid);

  transport.answers.push_back("not json");
  CHECK(!client.Jobs().outcome.ok());
  CHECK(client.broken());
  const auto sent = transport.sent.size();
  CHECK(!client.Jobs().outcome.ok());
  CHECK(transport.sent.size() == sent);  // a broken channel is not used again

  CannedTransport closed;
  Client dead(closed);
  CHECK(dead.Jobs().outcome.message == "tinto did not answer" && dead.broken());
}

void TestQueries() {
  CannedTransport transport;
  Client client(transport);
  transport.answers.push_back(
      R"({"jsonrpc":"2.0","id":1,"result":{"outcome":{"ok":true},"entries":[{"trash_id":"t","job_id":"a","target":"audio","name":"Retro","deleted_at":"2026-12-25T10:00:00Z","days_left":15},{"trash_id":"u","job_id":"b","target":"job"}]}})");
  const auto trash = client.Trash();
  CHECK(trash.outcome.ok() && trash.entries.size() == 2);
  if (trash.entries.size() == 2) {
    const auto& first = trash.entries[0];
    CHECK(first.trash_id == "t" && first.job_id == "a" && first.name == "Retro");
    CHECK(first.target == tinto::app::DeleteTarget::kAudio && first.days_left == 15);
    CHECK(first.deleted_at == "2026-12-25T10:00:00Z");
    CHECK(trash.entries[1].target == tinto::app::DeleteTarget::kJob);
  }

  transport.answers.push_back(
      R"({"jsonrpc":"2.0","id":2,"result":{"outcome":{"ok":true},"inputs":["Mic A","Mic B"]}})");
  const auto devices = client.Devices();
  CHECK(devices.outcome.ok() && devices.inputs == std::vector<std::string>({"Mic A", "Mic B"}));

  transport.answers.push_back(
      R"({"jsonrpc":"2.0","id":3,"result":{"outcome":{"ok":true},"job_id":"a","transcribe":[{"run_id":"r1","model":"m","state":"complete","started":"s","finished":"f","latest":true,"speakers":0,"path":"/p"}],"diarize":[{"run_id":"d1","speakers":2,"latest":false}]}})");
  const auto runs = client.Runs("a");
  CHECK(runs.outcome.ok() && runs.job_id == "a");
  CHECK(runs.transcribe.size() == 1 && runs.diarize.size() == 1);
  if (runs.transcribe.size() == 1 && runs.diarize.size() == 1) {
    const auto& run = runs.transcribe[0];
    CHECK(run.run_id == "r1" && run.model == "m" && run.state == "complete");
    CHECK(run.started == "s" && run.finished == "f" && run.latest && run.path == "/p");
    CHECK(runs.diarize[0].speakers == 2 && !runs.diarize[0].latest);
  }
  CHECK(transport.sent.at(2).find(R"("job_id":"a")") != std::string::npos);

  // A full setup subscribes to progress first; the lines arrive before the answer.
  transport.answers.push_back(R"({"jsonrpc":"2.0","id":4,"result":{"enabled":true}})");
  transport.answers.push_back(
      R"({"jsonrpc":"2.0","method":"progress","params":{"id":5,"line":"calibrate: measuring"}})");
  transport.answers.push_back(
      R"({"jsonrpc":"2.0","id":5,"result":{"outcome":{"ok":true},"profile":{"path":"/p","cores_physical":8,"transcription_model":"small","avx2":true},"cuda":{"available":false,"reason":"none"},"warnings":["w"]}})");
  std::vector<std::string> lines;
  tinto::app::SetupRequest request;
  request.skip_models = true;
  const auto setup = client.Init(request, [&](const std::string& line) { lines.push_back(line); });
  CHECK(setup.outcome.ok() && !client.broken());
  CHECK(lines == std::vector<std::string>({"calibrate: measuring"}));
  CHECK(setup.profile.path == "/p" && setup.profile.cores_physical == 8);
  CHECK(setup.profile.transcription_model == "small" && setup.profile.avx2);
  CHECK(!setup.cuda.available && setup.cuda.reason == "none");
  CHECK(setup.warnings == std::vector<std::string>({"w"}));
  CHECK(transport.sent.at(3).find(R"("method":"subscribe_progress")") != std::string::npos);
  CHECK(transport.sent.at(4).find(R"("method":"init")") != std::string::npos);
  CHECK(transport.sent.at(4).find(R"("skip_models":true)") != std::string::npos);
  CHECK(transport.sent.at(4).find("calibrate_only") == std::string::npos);

  // Without a callback nothing is subscribed.
  transport.answers.push_back(R"({"jsonrpc":"2.0","id":6,"result":{"outcome":{"ok":true}}})");
  CHECK(client.Init(request).outcome.ok());
  CHECK(transport.sent.at(5).find(R"("method":"init")") != std::string::npos);
}

void SetEnv(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

template <typename Done>
bool Wait(Done done) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
  while (!done()) {
    if (std::chrono::steady_clock::now() > deadline) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  return true;
}

// The calls the tray tabs make: what is sent for each option and what comes back.
void TestCalls() {
  namespace app = tinto::app;
  CannedTransport transport;
  Client client(transport);
  int id = 0;
  const auto answer = [&](const std::string& result) {
    transport.answers.push_back(R"({"jsonrpc":"2.0","id":)" + std::to_string(++id) +
                                R"(,"result":)" + result + "}");
  };
  const auto sent = [&](const char* text) {
    return transport.sent.back().find(text) != std::string::npos;
  };

  answer(R"({"outcome":{"ok":true},"job_id":"a","target":"audio","trash_id":"t"})");
  const auto restored = client.Restore({"a", app::DeleteTarget::kAudio, "t"});
  CHECK(restored.outcome.ok() && restored.job_id == "a" && restored.trash_id == "t");
  CHECK(restored.target == app::DeleteTarget::kAudio);
  CHECK(sent(R"("method":"restore")") && sent(R"("target":"audio")") && sent(R"("trash_id":"t")"));
  // Asking for the whole job is not the same as giving no target, which restores the newest deletion.
  answer(R"({"outcome":{"ok":true}})");
  client.Restore({"a", app::DeleteTarget::kJob, std::nullopt});
  CHECK(sent(R"("target":"job")") && !sent("trash_id"));
  answer(R"({"outcome":{"ok":true}})");
  client.Restore({"a", std::nullopt, std::nullopt});
  CHECK(!sent("target"));

  answer(R"({"outcome":{"ok":true},"target":"transcript"})");
  CHECK(client.Delete("a", app::DeleteTarget::kTranscript).target == app::DeleteTarget::kTranscript);
  CHECK(sent(R"("target":"transcript")"));
  answer(R"({"outcome":{"ok":true}})");
  client.Delete("a");
  CHECK(!sent("target"));

  // An incomplete setup is a full report with a failed outcome and no message.
  answer(R"({"outcome":{"ok":false,"message":""},"ready":false,"version":"v","data_dir":"d","profile_path":"p","has_profile":true,"os":"o","distro":"x","cores_physical":4,"ram_gb":16,"downloader_available":true,"transcription_built_in":true,"diarization_built_in":true,"cuda":{"available":true,"reason":"r"},"assets":[{"name":"n","label":"l","shown":false}],"models_total":3,"models_ready":2,"models_pending":1,"audio":{"enumerated":true,"backend":"b","inputs":1,"outputs":2},"worker_running":true})");
  const auto health = client.Health({true});
  CHECK(sent(R"("method":"health")") && sent(R"("detailed":true)"));
  CHECK(!health.outcome.ok() && health.outcome.message.empty() && !health.ready);
  CHECK(health.version == "v" && health.data_dir == "d" && health.profile_path == "p");
  CHECK(health.has_profile && health.os == "o" && health.distro == "x");
  CHECK(health.cores_physical == 4 && health.ram_gb == 16 && health.downloader_available);
  CHECK(health.transcription_built_in && health.diarization_built_in);
  CHECK(health.cuda.available && health.cuda.reason == "r");
  CHECK(health.assets.size() == 1 && health.assets[0].name == "n" &&
        health.assets[0].label == "l" && !health.assets[0].shown);
  CHECK(health.models_total == 3 && health.models_ready == 2 && health.models_pending == 1);
  CHECK(health.audio.enumerated && health.audio.backend == "b" && health.audio.inputs == 1 &&
        health.audio.outputs == 2 && health.worker_running);
  answer(R"({"outcome":{"ok":true},"ready":true})");
  CHECK(client.Health().ready);
  CHECK(sent(R"("detailed":false)"));

  std::vector<std::string> lines;
  const auto collect = [&](const std::string& line) { lines.push_back(line); };
  answer(R"({"enabled":true})");
  transport.answers.push_back(
      R"({"jsonrpc":"2.0","method":"progress","params":{"id":8,"line":"measuring"}})");
  answer(R"({"outcome":{"ok":true},"profile":{"transcription_model":"small"}})");
  app::SetupRequest calibrate;
  calibrate.lazy = calibrate.verify = true;
  calibrate.clip = "c.wav";
  CHECK(client.Calibrate(calibrate, collect).profile.transcription_model == "small");
  CHECK(sent(R"("method":"calibrate")") && sent(R"("lazy":true)") && sent(R"("verify":true)"));
  CHECK(sent(R"("clip":"c.wav")") && !sent("skip_models") && !sent("calibrate_only"));
  CHECK(lines == std::vector<std::string>({"measuring"}));

  lines.clear();
  answer(R"({"enabled":true})");
  transport.answers.push_back(
      R"({"jsonrpc":"2.0","method":"progress","params":{"id":10,"line":"downloading"}})");
  answer(R"({"outcome":{"ok":true},"installed":true,"compatible":true,"compatibility":"ok","download_bytes":5000000000,"backend":{"available":true,"reason":"gpu"}})");
  const auto cuda = client.SetupCuda({true, 5000000000u}, collect);
  CHECK(sent(R"("method":"cuda_setup")") && sent(R"("install":true)") &&
        sent(R"("expected_bytes":5000000000)"));
  CHECK(cuda.outcome.ok() && cuda.installed && cuda.compatible && cuda.compatibility == "ok");
  CHECK(cuda.download_bytes == 5000000000u && cuda.backend.available &&
        cuda.backend.reason == "gpu");
  CHECK(lines == std::vector<std::string>({"downloading"}));

  app::StageRequest stage;
  stage.job_id = "a";
  stage.stage = app::Stage::kTranscribe;
  stage.model = "m";
  stage.lang = "es";
  stage.threads = 3;
  answer(R"({"outcome":{"ok":true},"job_id":"a","launch":"started","worker_pid":7,"log_path":"l","state":"s","run_id":"r","percent":2.5,"backend":"CPU"})");
  const auto started = client.Start(stage);
  CHECK(started.outcome.ok() && started.launch == app::LaunchState::kStarted);
  CHECK(started.job_id == "a" && started.worker_pid == 7 && started.log_path == "l");
  CHECK(started.state == "s" && started.run_id == "r" && started.percent == 2.5 &&
        started.backend == "CPU");
  CHECK(sent(R"("method":"start")") && sent(R"("stage":"transcribe")") && sent(R"("model":"m")"));
  CHECK(sent(R"("lang":"es")") && sent(R"("threads":3)"));
  CHECK(!sent("speakers") && !sent("source") && !sent("device") && !sent("foreground"));
  stage = {};
  stage.job_id = "a";
  stage.stage = app::Stage::kDiarize;
  stage.speakers = 2;
  answer(R"({"outcome":{"ok":true},"launch":"starting"})");
  CHECK(client.Resume(stage).launch == app::LaunchState::kStarting);
  CHECK(sent(R"("method":"resume")") && sent(R"("stage":"diarize")") && sent(R"("speakers":2)"));
  CHECK(!sent("model") && !sent("lang") && !sent("threads"));
  stage = {};
  stage.job_id = "a";
  stage.stage = app::Stage::kRecord;
  stage.source = "both";
  stage.device = "d";
  answer(R"({"outcome":{"ok":true}})");
  client.Start(stage);
  CHECK(sent(R"("stage":"record")") && sent(R"("source":"both")") && sent(R"("device":"d")"));

  answer(R"({"outcome":{"ok":true},"state":"paused"})");
  CHECK(client.Stop({"a", app::Stage::kDiarize}).state == "paused");
  CHECK(sent(R"("method":"stop")") && sent(R"("stage":"diarize")"));

  answer(R"({"outcome":{"ok":true},"job_id":"a","run_id":"r","aligned_path":"p","speakers":2,"labeled_segments":9,"changed":true})");
  const auto aligned = client.Align({"a", "t1", "d2"});
  CHECK(aligned.outcome.ok() && aligned.job_id == "a" && aligned.run_id == "r");
  CHECK(aligned.aligned_path == "p" && aligned.speakers == 2 && aligned.labeled_segments == 9 &&
        aligned.changed);
  CHECK(sent(R"("transcribe_run":"t1")") && sent(R"("diarize_run":"d2")"));

  app::RecordRequest record;
  record.source = app::Source::kBoth;
  record.device = "mic";
  record.name = "N";
  answer(R"({"outcome":{"ok":true},"job_id":"j","launch":"started","worker_pid":3,"log_path":"l"})");
  const auto recording = client.Record(record);
  CHECK(recording.job_id == "j" && recording.launch == app::LaunchState::kStarted &&
        recording.worker_pid == 3 && recording.log_path == "l");
  CHECK(sent(R"("source":"both")") && sent(R"("device":"mic")") && sent(R"("name":"N")"));
  CHECK(!sent("process"));  // as asked: no automatic processing

  answer(R"({"outcome":{"ok":true},"jobs":[{"id":"a","stages":{"transcribe":{"state":"complete","model":"m","backend":"CPU"}}}]})");
  const auto jobs = client.Jobs();
  CHECK(jobs.jobs.at(0).stages[1].model == "m" && jobs.jobs.at(0).stages[1].backend == "CPU");
  CHECK(!client.broken() && transport.answers.empty());
}

// Every stage, run and trash call through the real server.
void TestTabs(Client& client) {
  namespace app = tinto::app;
  app::RecordRequest record;
  record.source = app::Source::kInput;
  record.device = "Fake headset";
  const auto recorded = client.Record(record);
  CHECK(recorded.outcome.ok() && !recorded.job_id.empty());
  if (!recorded.outcome.ok()) return;
  const std::string job = recorded.job_id;
  const auto state = [&](int stage) { return client.Status(job).job.stages[stage].state; };
  CHECK(Wait([&] { return client.Status(job).committed_seconds > 2.0; }));
  CHECK(client.Stop({job, app::Stage::kRecord}).outcome.ok());
  CHECK(Wait([&] { return state(0) == "complete"; }));
  CHECK(!client.Status(job).job.auto_process);

  app::StageRequest stage;
  stage.job_id = job;
  stage.stage = app::Stage::kTranscribe;
  stage.model = "chosen-model";
  stage.lang = "es";
  stage.threads = 2;
  SetEnv("TINTO_TEST_FAKE_DELAY_MS", "300");
  CHECK(client.Start(stage).outcome.ok());
  CHECK(Wait([&] { return state(1) == "running"; }));
  CHECK(client.Stop({job, app::Stage::kTranscribe}).state == "paused");
  SetEnv("TINTO_TEST_FAKE_DELAY_MS", "0");
  CHECK(client.Resume(stage).outcome.ok());
  CHECK(Wait([&] { return state(1) == "complete"; }));
  CHECK(client.Status(job).job.stages[1].model == "chosen-model");

  stage = {};
  stage.job_id = job;
  stage.stage = app::Stage::kDiarize;
  stage.speakers = 1;
  CHECK(client.Start(stage).outcome.ok());
  CHECK(Wait([&] { return state(2) == "complete"; }));
  const auto runs = client.Runs(job);
  CHECK(!runs.transcribe.empty() && !runs.diarize.empty());
  if (runs.transcribe.empty() || runs.diarize.empty()) return;
  const auto aligned =
      client.Align({job, runs.transcribe[0].run_id, runs.diarize[0].run_id});
  CHECK(aligned.outcome.ok() && aligned.run_id == runs.diarize[0].run_id);
  CHECK(fs::is_regular_file(fs::u8path(aligned.aligned_path)));
  CHECK(!client.Align({job, "nope", ""}).outcome.ok());

  const auto deleted = client.Delete(job, app::DeleteTarget::kTranscript);
  CHECK(deleted.outcome.ok() && !deleted.trash_id.empty());
  CHECK(client.Delete(job, app::DeleteTarget::kAudio).outcome.ok());
  const auto back = client.Restore({job, std::nullopt, deleted.trash_id});
  CHECK(back.outcome.ok() && back.target == app::DeleteTarget::kTranscript);
  CHECK(client.Restore({job, app::DeleteTarget::kAudio, std::nullopt}).outcome.ok());
  CHECK(state(1) == "complete" && !client.Status(job).job.audio_deleted);
  // The real server must accept the whole-job target, and must not restore anything else for it.
  CHECK(client.Delete(job, app::DeleteTarget::kTranscript).outcome.ok());
  CHECK(!client.Restore({job, app::DeleteTarget::kJob, std::nullopt}).outcome.ok());
  CHECK(client.Delete(job).outcome.ok());
  const auto whole = client.Restore({job, app::DeleteTarget::kJob, std::nullopt});
  CHECK(whole.outcome.ok() && whole.target == app::DeleteTarget::kJob);
  CHECK(client.Restore({job, app::DeleteTarget::kTranscript, std::nullopt}).outcome.ok());

  app::SetupRequest calibrate;
  calibrate.lazy = true;
  int lines = 0;
  CHECK(client.Calibrate(calibrate, [&](const std::string&) { ++lines; }).outcome.ok());
  CHECK(lines > 0);
  const auto health = client.Health({true});
  // A build without models lists no assets and is ready. One with models is not until each is
  // present or pending, and nothing was downloaded here.
  const bool complete = health.models_ready + health.models_pending == health.models_total;
  CHECK(health.outcome.ok() == complete && health.ready == complete);
  CHECK(health.has_profile && !health.version.empty());
  CHECK(health.assets.size() == health.models_total);
  CHECK(client.SetupCuda({}).outcome.ok());  // reports only, downloads nothing
}

JobSummary Job(const std::string& id, const char* record, const char* transcribe,
               const char* diarize, bool automatic = true) {
  JobSummary job;
  job.id = id;
  job.created = "2026-12-24T10:00:00.000Z";
  job.auto_process = automatic;
  const char* states[] = {record, transcribe, diarize};
  for (std::size_t i = 0; i < 3; ++i) {
    job.stages[i].state = states[i];
    if (job.stages[i].state == "running") job.stages[i].pid = 42;
  }
  return job;
}

void TestViews() {
  JobTracker tracker;
  CHECK(tracker.Update({}, Pending::kNone, 0).phase == Phase::kNoJobs);
  CHECK(tracker.Update({}, Pending::kStart, 0).phase == Phase::kStarting);

  auto view = tracker.Update({Job("old", "complete", "running", "pending"),
                              Job("live", "running", "running", "pending"),
                              Job("new", "complete", "complete", "complete")},
                             Pending::kNone, 0);
  CHECK(view.phase == Phase::kRecording && view.job_id == "live" && view.recording_id == "live");
  CHECK(view.busy);
  CHECK(tracker.Update({Job("live", "running", "pending", "pending")}, Pending::kStop, 0).phase ==
        Phase::kStopping);

  // Without a recording, a job being processed is shown before a newer finished one.
  auto transcribing = Job("old", "complete", "running", "pending");
  transcribing.stages[1].percent = 40;
  view = tracker.Update({transcribing, Job("new", "complete", "complete", "complete")},
                        Pending::kNone, 0);
  CHECK(view.phase == Phase::kTranscribing && view.job_id == "old" && view.recording_id.empty());
  CHECK(view.stages[0].fraction == 1.0 && view.stages[1].fraction == 0.4);
  CHECK(view.stages[1].running && !view.stages[2].running);

  view = tracker.Update({Job("a", "complete", "complete", "running")}, Pending::kNone, 0);
  CHECK(view.phase == Phase::kDiarizing);
  CHECK(tracker.Update({Job("a", "complete", "complete", "pending")}, Pending::kNone, 0).phase ==
        Phase::kDiarizing);
  CHECK(tracker.Update({Job("a", "complete", "pending", "pending")}, Pending::kNone, 0).phase ==
        Phase::kTranscribing);
  CHECK(tracker.Update({Job("a", "complete", "pending", "pending", false)}, Pending::kNone, 0)
            .phase == Phase::kReady);
  CHECK(tracker.Update({Job("a", "complete", "paused", "pending")}, Pending::kNone, 0).phase ==
        Phase::kPaused);
  auto failed = Job("a", "complete", "failed", "pending");
  failed.stages[1].error = "model missing";
  view = tracker.Update({failed}, Pending::kNone, 0);
  CHECK(view.phase == Phase::kFailed && view.problem == "model missing" && !view.busy);

  // A recording that is starting looks interrupted for a moment.
  auto starting = Job("s", "failed", "pending", "pending");
  starting.stages[0].interrupted = true;
  starting.stages[0].error = "interrupted: the worker process is not running";
  view = tracker.Update({starting}, Pending::kNone, 1000);
  CHECK(view.phase == Phase::kStarting && view.problem.empty() && view.busy);
  CHECK(tracker.Update({starting}, Pending::kNone, 1000 + kInterruptedGraceMs - 1).phase ==
        Phase::kStarting);
  view = tracker.Update({starting}, Pending::kNone, 1000 + kInterruptedGraceMs);
  CHECK(view.phase == Phase::kFailed && !view.problem.empty() && !view.busy);

  // Deleting the transcript of a finished automatic job leaves transcription pending for good.
  JobTracker finished;
  view = finished.Update({Job("d", "complete", "pending", "complete")}, Pending::kNone, 0);
  CHECK(view.phase == Phase::kReady && !view.busy);
  // Without a finished diarization the wait for the next worker is limited.
  const auto waiting = Job("w", "complete", "pending", "pending");
  CHECK(finished.Update({waiting}, Pending::kNone, 1000).phase == Phase::kTranscribing);
  CHECK(finished.Update({waiting}, Pending::kNone, 1000 + kHandoffGraceMs - 1).phase ==
        Phase::kTranscribing);
  CHECK(finished.Update({waiting}, Pending::kNone, 1000 + kHandoffGraceMs).phase == Phase::kReady);
  CHECK(finished.Update({waiting}, Pending::kNone, 5000 + kHandoffGraceMs).phase == Phase::kReady);
  // The next handoff of the same job gets its own wait.
  CHECK(finished.Update({Job("w", "complete", "complete", "pending")}, Pending::kNone,
                        9000 + kHandoffGraceMs)
            .phase == Phase::kDiarizing);

  // Only the default install folder may use the icon GUID.
  const auto root = fs::temp_directory_path() / "tinto-tray-client-install";
  fs::create_directories(root / "Programs" / "tinto");
  fs::create_directories(root / "elsewhere");
  CHECK(IsDefaultInstallDir(root / "Programs" / "." / "tinto", root));
  CHECK(!IsDefaultInstallDir(root / "elsewhere", root));
  CHECK(!IsDefaultInstallDir(root / "Programs" / "tinto", root / "elsewhere"));
  CHECK(!IsDefaultInstallDir(root / "Programs" / "tinto", {}));
  fs::remove_all(root);

  // An unreadable job is never shown.
  JobSummary invalid;
  invalid.id = "broken";
  invalid.valid = false;
  CHECK(tracker.Update({Job("a", "complete", "complete", "complete"), invalid}, Pending::kNone, 0)
            .job_id == "a");
}

void TestTimeAndWave() {
  CHECK(ParseUtcSeconds("1970-01-01T00:00:00Z") == 0);
  CHECK(ParseUtcSeconds("2026-12-24T10:00:01.500Z") == 1798106401);
  CHECK(ParseUtcSeconds("2024-03-01T00:00:00Z") == 1709251200);
  CHECK(!ParseUtcSeconds("?"));
  CHECK(FormatClock(3723) == "01:02:03");
  CHECK(FormatClock(-5) == "00:00:00");

  const float samples[] = {0.1f, -0.2f, 0.3f, -0.4f, 0.5f, 0.9f};
  Column columns[4];
  // Samples 2..7 of the stream, two per column; column [6,8) is the last complete one.
  WaveColumns(samples, 6, 8, 2, columns, 4);
  CHECK(columns[0].low == 0.0f && columns[0].high == 0.0f);  // [0,2): no data
  CHECK(columns[1].low == -0.2f && columns[1].high == 0.1f);
  CHECK(columns[3].high == 0.9f && columns[3].low == 0.0f);
  // Samples 3..8: the column [8,10) is incomplete, so [6,8) stays the rightmost one.
  WaveColumns(samples, 6, 9, 2, columns, 4);
  CHECK(columns[3].low == -0.4f && columns[3].high == 0.5f);
  WaveColumns(samples, 0, 0, 2, columns, 4);
  CHECK(columns[3].high == 0.0f);
}

void TestLifecycle(const fs::path& home, const fs::path& worker, const std::string& version) {
  std::error_code ec;
  fs::remove_all(home, ec);
  SetEnv("TINTO_HOME", home.string());
  CHECK(DataDir() == home);
  auto services = tinto::testsupport::MakeFakeServices();
  services.worker_executable = worker;
  tinto::app::App app(std::move(services));
  ServeTransport transport(app);
  Client client(transport);
  CHECK(client.Handshake(version).ok());
  CHECK(client.Jobs().outcome.ok() && client.Jobs().jobs.empty());

  const auto recorded = client.Record();
  CHECK(recorded.outcome.ok() && !recorded.job_id.empty());
  if (!recorded.outcome.ok()) {
    std::cerr << recorded.outcome.message << "\n";
    return;
  }
  JobTracker tracker;
  JobView view;
  const auto look = [&] {
    view = tracker.Update(client.Jobs().jobs, Pending::kNone, 0);
    return view.phase;
  };
  CHECK(Wait([&] { return look() == Phase::kRecording; }));
  CHECK(view.job_id == recorded.job_id && fs::is_directory(JobDir(view.job_id)));
  CHECK(client.Jobs().jobs.at(0).auto_process);
  CHECK(client.Rename(view.job_id, "Sprint review \xE4\xBC\x9A").outcome.ok());
  CHECK(!client.Rename(view.job_id, " ").outcome.ok());
  CHECK(!client.Delete(view.job_id).outcome.ok());  // a running job cannot be deleted

  // "Recording" shows before any audio exists, and an empty recording cannot be processed.
  CHECK(Wait([&] { return client.Status(recorded.job_id).committed_seconds > 0.0; }));
  CHECK(client.StopRecording(recorded.job_id).outcome.ok());
  CHECK(Wait([&] { return look() == Phase::kReady && view.stages[2].complete; }));
  CHECK(view.name == "Sprint review \xE4\xBC\x9A" && !view.busy);
  CHECK(client.Status(view.job_id).committed_seconds > 0.0);
  const auto runs = client.Runs(view.job_id);
  CHECK(runs.outcome.ok() && runs.transcribe.size() == 1 && runs.diarize.size() == 1);
  if (runs.transcribe.size() == 1 && runs.diarize.size() == 1) {
    CHECK(runs.transcribe[0].latest && runs.transcribe[0].state == "complete");
    CHECK(fs::is_regular_file(fs::u8path(runs.transcribe[0].path)));
    CHECK(runs.diarize[0].latest && runs.diarize[0].speakers > 0);
  }
  const auto devices = client.Devices();
  CHECK(devices.outcome.ok() && devices.inputs.size() == 2);
  CHECK(client.Delete(view.job_id).outcome.ok());
  CHECK(client.Jobs().jobs.empty());
  const auto trash = client.Trash();
  CHECK(trash.outcome.ok() && trash.entries.size() == 1);
  if (trash.entries.size() == 1) {
    CHECK(trash.entries[0].job_id == recorded.job_id && trash.entries[0].days_left == 15);
    CHECK(trash.entries[0].name == "Sprint review \xE4\xBC\x9A");
  }
  tinto::app::SetupRequest setup;
  setup.skip_models = true;
  CHECK(client.Init(setup, [](const std::string&) {}).outcome.ok());
  CHECK(fs::is_regular_file(home / "profile.json"));
  TestTabs(client);
  CHECK(!client.broken());
  if (g_failures == 0) fs::remove_all(home, ec);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  TestProtocolErrors();
  TestQueries();
  TestCalls();
  TestViews();
  TestTimeAndWave();
  TestLifecycle(argv[1], argv[2], argv[3]);
  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "tray client tests passed\n";
  return 0;
}

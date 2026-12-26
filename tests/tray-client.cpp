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

void SetHome(const fs::path& home) {
#ifdef _WIN32
  _putenv_s("TINTO_HOME", home.string().c_str());
#else
  setenv("TINTO_HOME", home.c_str(), 1);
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

void TestLifecycle(const fs::path& home, const fs::path& worker, const std::string& version) {
  std::error_code ec;
  fs::remove_all(home, ec);
  SetHome(home);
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
  CHECK(!client.broken());
  if (g_failures == 0) fs::remove_all(home, ec);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  TestProtocolErrors();
  TestQueries();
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

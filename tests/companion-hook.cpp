// When a recording asks for the desktop companion: once per accepted recording, never for an
// invalid or failed request or from the detached worker, and without changing the outcome.
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "fake_services.hpp"
#include "tinto/app/app.hpp"
#include "tinto/app/serialization.hpp"

namespace fs = std::filesystem;
using namespace tinto::app;

static int g_failures = 0;
#define CHECK(expr)                                                             \
  do {                                                                          \
    if (!(expr)) {                                                              \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " #expr "\n"; \
      ++g_failures;                                                             \
    }                                                                           \
  } while (0)

namespace {

struct InstantRecorder : IRecordBackend {
  bool check = true;
  bool Check(std::string& error) override {
    if (!check) error = "no microphone";
    return check;
  }
  // Publishes readiness and returns at once, like a recording stopped immediately.
  bool Run(const RecordRun& run, std::string&) override {
    if (run.ready) run.ready();
    return true;
  }
};

void SetEnvVar(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  if (value.empty()) unsetenv(name);
  else setenv(name, value.c_str(), 1);
#endif
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const fs::path home = argv[1];
  std::error_code ec;
  fs::remove_all(home, ec);
  SetEnvVar("TINTO_HOME", home.string());

  std::atomic<int> started{0};
  auto recorder = std::make_shared<InstantRecorder>();
  const auto make = [&](const fs::path& worker) {
    auto services = tinto::testsupport::MakeFakeServices();
    services.recorder = recorder;
    services.worker_executable = worker;
    services.start_companion = [&] { ++started; };
    return services;
  };
  App app(make(argv[2]));

  RecordRequest request;
  request.foreground = true;
  request.source = Source::kSystem;
  request.device = "x";
  CHECK(!app.Record(request).outcome.ok() && started == 0);
  request = {};
  request.foreground = true;
  request.name = " ";
  CHECK(!app.Record(request).outcome.ok() && started == 0);
  request.name.reset();
  recorder->check = false;
  CHECK(!app.Record(request).outcome.ok() && started == 0);
  recorder->check = true;

  const auto foreground = app.Record(request);
  CHECK(foreground.outcome.ok() && foreground.recorded && started == 1);

  // The detached worker inherits the job from the command that launched it, which already
  // started the companion.
  RecordRequest create;
  create.foreground = true;
  const auto pending = app.Record(create);
  CHECK(started == 2 && pending.outcome.ok());
  SetEnvVar("TINTO_RECORD_JOB", pending.job_id);
  RecordRequest worker;
  worker.foreground = true;
  const auto adopted = app.Record(worker);
  CHECK(adopted.outcome.ok() && adopted.job_id == pending.job_id && started == 2);

  // A companion that fails to start changes nothing.
  auto throwing = make(argv[2]);
  throwing.start_companion = [] { throw std::runtime_error("boom"); };
  App unlucky(std::move(throwing));
  request = {};
  request.foreground = true;
  const auto ignored = unlucky.Record(request);
  CHECK(ignored.outcome.ok() && ignored.recorded);

  // No worker to launch: the request fails and the companion is not started.
  App broken(make({}));
  CHECK(!broken.Record({}).outcome.ok() && started == 2);

  // A detached launch starts it once, after the worker is launched.
  RecordRequest detached;
  const auto launched = app.Record(detached);
  CHECK(launched.outcome.ok() && launched.launch != LaunchState::kNone && started == 3);
  CHECK(app.Status({launched.job_id}).job.auto_process == false);
  CHECK(ToJson(app.Status({launched.job_id})).find(R"("auto_process":false)") != std::string::npos);

  // Stop the detached recording (on Windows it has published itself by now; elsewhere the
  // fork may still be starting).
  bool stopped = false;
  for (int i = 0; i < 100 && !stopped; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    stopped = app.StopStage({launched.job_id, Stage::kRecord}).outcome.ok();
  }
  CHECK(stopped);

  // With automatic processing too. Last: it launches a transcription worker, whose fork can hold
  // the recording lock for a moment.
  request = {};
  request.foreground = true;
  request.process = true;
  CHECK(app.Record(request).outcome.ok() && started == 4);
  std::this_thread::sleep_for(std::chrono::seconds(1));

  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "companion hook tests passed\n";
  return 0;
}

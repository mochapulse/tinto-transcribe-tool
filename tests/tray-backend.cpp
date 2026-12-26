// The tray's backend against a real `tinto serve` child (fake services): start and stop through
// the pipes, errors, and a shutdown that leaves a running recording alone.
#include <windows.h>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>

#include "backend.hpp"

namespace fs = std::filesystem;
using tinto::client::Phase;
using tinto::tray::Backend;

static int g_failures = 0;
#define CHECK(expr)                                                             \
  do {                                                                          \
    if (!(expr)) {                                                              \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " #expr "\n"; \
      ++g_failures;                                                             \
    }                                                                           \
  } while (0)

template <typename Done>
static bool Wait(Done done) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
  while (!done()) {
    if (std::chrono::steady_clock::now() > deadline) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  return true;
}

static tinto::app::RecordRequest Automatic() {
  tinto::app::RecordRequest request;
  request.process = true;
  return request;
}

int wmain(int argc, wchar_t** argv) {
  if (argc < 4) return 2;
  const fs::path home = argv[1], tinto = argv[2];
  const std::string version = fs::path(argv[3]).string();
  std::error_code ec;
  fs::remove_all(home, ec);
  _wputenv_s(L"TINTO_HOME", home.c_str());

  {
    Backend other(tinto, "0.0.0", [] {});
    CHECK(Wait([&] { return !other.Get().error.empty(); }));
    CHECK(other.Get().error.find("version") != std::string::npos && !other.Get().ready);
  }
  {
    Backend missing(home / "no-such.exe", version, [] {});
    CHECK(Wait([&] { return !missing.Get().error.empty(); }));
  }

  std::string job;
  {
    Backend backend(tinto, version, [] {});
    backend.SetWatched(true);
    CHECK(Wait([&] { return backend.Get().ready; }));
    CHECK(backend.Get().view.phase == Phase::kNoJobs);
    backend.StartRecording(Automatic());
    CHECK(Wait([&] { return backend.Get().view.phase == Phase::kRecording; }));
    job = backend.Get().view.recording_id;
    // The input devices are read once the panel is watched.
    CHECK(Wait([&] { return backend.Get().devices.size() == 2; }));
    // A new name during the recording is saved and the recording goes on.
    backend.Rename(job, "Budget review");
    CHECK(Wait([&] { return backend.Get().view.name == "Budget review"; }));
    CHECK(backend.Get().view.phase == Phase::kRecording && backend.Get().view.recording_id == job);
    CHECK(backend.Get().jobs.size() == 1 && backend.Get().jobs[0].view.name == "Budget review");
    backend.StopRecording(job);
    CHECK(Wait([&] {
      return backend.Get().view.phase == Phase::kReady && backend.Get().view.stages[2].complete;
    }));
    CHECK(backend.Get().recorded_seconds > 0.0 && backend.Get().error.empty());
    CHECK(backend.Get().view.name == "Budget review");
    const auto alerts = backend.TakeAlerts();
    CHECK(alerts.size() == 1 && alerts[0].title == "tinto: job complete");
    CHECK(backend.TakeAlerts().empty());
    backend.Rename(job, "Weekly sync");
    CHECK(Wait([&] { return backend.Get().view.name == "Weekly sync"; }));
    backend.Rename(job, " ");
    CHECK(Wait([&] { return !backend.Get().error.empty(); }));
    backend.ClearError();
    CHECK(backend.Get().error.empty());
    // The list is newest first, with each job's stages and length. The options reach `record`.
    tinto::app::RecordRequest named;
    named.source = tinto::app::Source::kInput;
    named.device = "Fake headset";
    named.name = "Second";
    backend.StartRecording(named);
    CHECK(Wait([&] { return backend.Get().view.phase == Phase::kRecording; }));
    const std::string second = backend.Get().view.recording_id;
    backend.StopRecording(second);
    CHECK(Wait([&] {
      const auto snapshot = backend.Get();
      return snapshot.view.phase == Phase::kReady && snapshot.jobs.size() == 2 &&
             snapshot.jobs[1].seconds > 0.0;
    }));
    {
      const auto snapshot = backend.Get();
      CHECK(snapshot.jobs.size() == 2 && snapshot.jobs[0].view.job_id == second &&
            snapshot.jobs[0].view.name == "Second" && snapshot.jobs[1].view.job_id == job);
      CHECK(snapshot.jobs.size() == 2 && snapshot.jobs[1].view.stages[2].complete);
      // Without automatic processing only the recording is done.
      CHECK(!snapshot.view.stages[1].complete && !snapshot.view.stages[1].running);
    }
    backend.Delete(second);
    backend.Delete(job);
    CHECK(Wait([&] { return backend.Get().view.phase == Phase::kNoJobs; }));
    CHECK(backend.Get().jobs.empty());
    // Closing the tray while it records leaves the recording running.
    backend.StartRecording(Automatic());
    CHECK(Wait([&] { return backend.Get().view.phase == Phase::kRecording; }));
  }
  {
    Backend again(tinto, version, [] {});
    CHECK(Wait([&] { return again.Get().view.phase == Phase::kRecording; }));
    again.StopRecording(again.Get().view.recording_id);
    CHECK(Wait([&] {
      return again.Get().view.phase == Phase::kReady && again.Get().view.stages[2].complete;
    }));
  }

  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  fs::remove_all(home, ec);
  std::cout << "tray backend tests passed\n";
  return 0;
}

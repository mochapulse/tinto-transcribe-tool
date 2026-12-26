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

static bool Pending(const tinto::tray::Snapshot& s, const std::string& job, tinto::app::Stage stage) {
  for (const auto& command : s.pending) {
    if (command.job_id == job && command.stage == stage) return true;
  }
  return false;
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

  // The job view: stages started, stopped and resumed with options, runs, alignment, partial
  // deletions and the audio length of every job.
  {
    _wputenv_s(L"TINTO_TEST_FAKE_DELAY_MS", L"700");  // per window of one second of audio
    Backend backend(tinto, version, [] {});
    backend.SetWatched(true);
    CHECK(Wait([&] { return backend.Get().view.phase == Phase::kReady; }));
    tinto::app::RecordRequest plain;
    backend.StartRecording(plain);
    CHECK(Wait([&] { return backend.Get().view.phase == Phase::kRecording; }));
    const std::string id = backend.Get().view.recording_id;
    std::this_thread::sleep_for(std::chrono::seconds(4));
    backend.StopRecording(id);
    CHECK(Wait([&] {
      const auto s = backend.Get();
      return s.view.job_id == id && s.view.phase == Phase::kReady;
    }));
    backend.SetViewed(id);
    CHECK(Wait([&] { return backend.Get().runs.job_id == id; }));
    CHECK(backend.Get().runs.transcribe.empty() && backend.Get().transcript.empty());

    tinto::app::StageRequest transcribe;
    transcribe.job_id = id;
    transcribe.model = "turbo";
    transcribe.lang = "es";
    transcribe.threads = 2;
    backend.StartStage(transcribe, false);
    // The stage is marked as waiting at once, so its button cannot be pressed twice.
    CHECK(Pending(backend.Get(), id, tinto::app::Stage::kTranscribe));
    CHECK(Wait([&] {
      const auto s = backend.Get();
      return s.view.stages[1].running && !Pending(s, id, tinto::app::Stage::kTranscribe);
    }));
    backend.StopStage(id, tinto::app::Stage::kTranscribe);
    CHECK(Wait([&] { return backend.Get().view.stages[1].paused; }));
    backend.StartStage(transcribe, false);  // a paused stage is resumed, not started
    CHECK(Wait([&] { return backend.Get().error.find("resume") != std::string::npos; }));
    _wputenv_s(L"TINTO_TEST_FAKE_DELAY_MS", L"0");
    backend.StartStage(transcribe, true);
    CHECK(Wait([&] { return backend.Get().view.stages[1].complete; }));
    CHECK(backend.Get().error.empty());

    tinto::app::StageRequest speakers;
    speakers.job_id = id;
    speakers.stage = tinto::app::Stage::kDiarize;
    speakers.speakers = 2;
    speakers.threads = 2;
    backend.StartStage(speakers, false);
    CHECK(Wait([&] {
      const auto s = backend.Get();
      return s.view.stages[2].complete && s.runs.transcribe.size() == 1 &&
             s.runs.diarize.size() == 1 && !s.transcript.empty();
    }));
    CHECK(backend.Get().transcript.filename() == "transcript.md" &&
          fs::exists(backend.Get().transcript));
    backend.Align({id, backend.Get().runs.transcribe[0].run_id,
                   backend.Get().runs.diarize[0].run_id});
    CHECK(Wait([&] {
      const auto s = backend.Get();
      return !s.notice.empty() && s.transcript.filename() == "aligned.md";
    }));
    CHECK(backend.Get().error.empty());
    backend.Align({id, "no-such-run", ""});
    CHECK(Wait([&] { return !backend.Get().error.empty(); }));
    CHECK(backend.Get().notice.empty());

    // With several speaker runs "open" gives the newest file, whichever run is the latest.
    const std::string text = backend.Get().runs.transcribe[0].run_id;
    const std::string first = backend.Get().runs.diarize[0].run_id;
    const auto opens = [&](const std::string& run) {
      return Wait([&] {
        const auto s = backend.Get();
        return s.transcript.filename() == "aligned.md" &&
               s.transcript.parent_path().filename() == run;
      });
    };
    const auto again = [&](std::size_t runs) {
      backend.StartStage(speakers, false);
      CHECK(Wait([&] {
        const auto s = backend.Get();
        return s.runs.diarize.size() == runs && s.view.stages[2].complete && s.pending.empty();
      }));
      return backend.Get().runs.diarize.back().run_id;
    };
    const std::string second_run = again(2);
    backend.Align({id, text, second_run});
    CHECK(opens(second_run));
    const std::string third_run = again(3);  // not aligned
    CHECK(opens(second_run));
    backend.Align({id, text, third_run});
    CHECK(opens(third_run));
    // An older run aligned again is opened, also when its file needed no change.
    backend.Align({id, text, first});
    CHECK(opens(first));
    CHECK(backend.Get().error.empty());

    backend.Delete(id, tinto::app::DeleteTarget::kTranscript);
    CHECK(Wait([&] {
      const auto s = backend.Get();
      return s.runs.transcribe.empty() && !s.view.stages[1].complete && s.transcript.empty();
    }));
    backend.Delete(id, tinto::app::DeleteTarget::kAudio);
    CHECK(Wait([&] {
      const auto s = backend.Get();
      return !s.jobs.empty() && s.jobs[0].view.job_id == id && s.jobs[0].audio_deleted;
    }));

    // Lengths are read for every job, not only for the newest ones.
    for (int i = 0; i < 4; ++i) {
      backend.StartRecording(plain);
      CHECK(Wait([&] { return backend.Get().view.phase == Phase::kRecording; }));
      const std::string next = backend.Get().view.recording_id;
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      backend.StopRecording(next);
      CHECK(Wait([&] { return backend.Get().view.phase != Phase::kRecording &&
                              backend.Get().view.recording_id.empty(); }));
    }
    CHECK(Wait([&] {
      const auto s = backend.Get();
      if (s.jobs.size() < 6) return false;
      for (const auto& job : s.jobs) {
        if (job.seconds <= 0.0) return false;
      }
      return true;
    }));
    // A tray opened later reads them all too.
    Backend later(tinto, version, [] {});
    later.SetWatched(true);
    CHECK(Wait([&] {
      const auto s = later.Get();
      if (s.jobs.size() < 6) return false;
      for (const auto& job : s.jobs) {
        if (job.seconds <= 0.0) return false;
      }
      return true;
    }));
  }

  // The trash: listed while asked for, and an entry restored as it was listed.
  {
    Backend backend(tinto, version, [] {});
    backend.SetWatched(true);
    CHECK(Wait([&] { return backend.Get().ready && !backend.Get().jobs.empty(); }));
    const std::string id = backend.Get().jobs[0].view.job_id;
    const std::size_t jobs = backend.Get().jobs.size();
    const std::string name = backend.Get().jobs[0].view.name;
    CHECK(!backend.Get().trash_read);
    backend.WatchTrash(true);
    CHECK(Wait([&] { return backend.Get().trash_read; }));
    using tinto::app::DeleteTarget;
    const auto find = [&](DeleteTarget target) {
      for (const auto& entry : backend.Get().trash.entries) {
        if (entry.job_id == id && entry.target == target) return entry;
      }
      return tinto::app::TrashEntry{};
    };
    backend.Delete(id, DeleteTarget::kAudio);
    backend.Delete(id);
    CHECK(Wait([&] {
      return !find(DeleteTarget::kJob).trash_id.empty() &&
             !find(DeleteTarget::kAudio).trash_id.empty() && backend.Get().jobs.size() == jobs - 1;
    }));
    const auto whole = find(DeleteTarget::kJob);
    const auto audio = find(DeleteTarget::kAudio);
    CHECK(whole.name == name && whole.days_left == 15);
    // The audio cannot come back without its job, and the failure is told.
    backend.Restore({id, audio.target, audio.trash_id}, name);
    CHECK(Wait([&] {
      return backend.Get().error.find("restore the whole job first") != std::string::npos &&
             backend.Get().restoring.empty();
    }));
    CHECK(backend.Get().notice.empty() && !find(DeleteTarget::kAudio).trash_id.empty());
    backend.Restore({id, whole.target, whole.trash_id}, name);
    // Marked at once, and asked for only once.
    CHECK(backend.Get().restoring.size() == 1);
    backend.Restore({id, whole.target, whole.trash_id}, name);
    CHECK(backend.Get().restoring.size() == 1);
    CHECK(Wait([&] {
      const auto s = backend.Get();
      return s.jobs.size() == jobs && s.restoring.empty() &&
             find(DeleteTarget::kJob).trash_id.empty();
    }));
    CHECK(backend.Get().error.empty() && backend.Get().notice == "Restored " + name);
    backend.Restore({id, audio.target, audio.trash_id}, name);
    CHECK(Wait([&] {
      const auto s = backend.Get();
      return !s.jobs.empty() && s.jobs[0].view.job_id == id && !s.jobs[0].audio_deleted &&
             find(DeleteTarget::kAudio).trash_id.empty();
    }));
    backend.WatchTrash(false);
    CHECK(!backend.Get().trash_read && backend.Get().trash.entries.empty());
  }

  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  fs::remove_all(home, ec);
  std::cout << "tray backend tests passed\n";
  return 0;
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>

#include "tinto/job_store.hpp"
#include "tinto/paths.hpp"
#include "tinto/timestamp.hpp"
#include "tinto/version.hpp"

#ifndef _WIN32
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
namespace {
int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}
std::string Slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream b;
  b << in.rdbuf();
  return b.str();
}
void SetHome(const std::string& dir) {
#ifdef _WIN32
  _putenv_s("TINTO_HOME", dir.c_str());
#else
  setenv("TINTO_HOME", dir.c_str(), 1);
#endif
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: job-store-test <scratch-dir>\n";
    return 2;
  }
  const fs::path scratch = fs::path(argv[1]);
  std::error_code ec;
  fs::remove_all(scratch, ec);
  fs::create_directories(scratch);
  SetHome(scratch.string());
  using namespace tinto;

  Check(jobs::JobsDir() == paths::home() / "jobs", "jobs dir under TINTO_HOME");

  // Presentation uses the offset in force at the instant being displayed.
#ifdef _WIN32
  _putenv_s("TZ", "UTC0");
  _tzset();
#else
  setenv("TZ", "UTC", 1);
  tzset();
#endif
  const auto instant = time::ParseUtc("2026-12-21T13:19:34.123Z");
  Check(instant.has_value(), "parse millisecond UTC instant");
  if (!instant) return 1;
  Check(time::DirectoryName(*instant) == "2026-12-21_13-19-34.123", "exact UTC name");
  Check(time::FormatLocal(*instant) == "2026-12-21T13:19:34.123+00:00", "exact UTC display");
  Check(!time::ParseUtc("2026-02-31T13:19:34Z"), "invalid UTC date rejected");
#ifdef _WIN32
  _putenv_s("TZ", "COT5");
  _tzset();
#else
  setenv("TZ", "America/Bogota", 1);
  tzset();
#endif
  Check(time::DirectoryName(*instant) == "2026-12-21_08-19-34.123", "exact Bogota name");
  Check(time::FormatLocal(*instant) == "2026-12-21T08:19:34.123-05:00", "exact Bogota display");
#ifndef _WIN32
  setenv("TZ", "America/New_York", 1);
  tzset();
  const auto earlier = time::ParseUtc("2026-11-01T05:30:00.123Z").value();
  const auto later = time::ParseUtc("2026-11-01T06:30:00.123Z").value();
  Check(time::DirectoryName(earlier) == time::DirectoryName(later), "fall-back repeats local names");
  Check(time::FormatLocal(earlier) == "2026-11-01T01:30:00.123-04:00" &&
            time::FormatLocal(later) == "2026-11-01T01:30:00.123-05:00",
        "each side of DST fall-back has its own offset");
  const auto repeated = scratch / "repeated";
  const auto first_reservation = jobs::ReserveTimestampDirectory(repeated, [&] { return earlier; });
  Check(first_reservation.has_value(), "reserve first repeated wall time");
  if (!first_reservation) return 1;
  int samples = 0;
  const auto second_reservation = jobs::ReserveTimestampDirectory(repeated, [&] {
    return samples++ < 2 ? later : later + 1;
  });
  Check(second_reservation && second_reservation->utc_ms == later + 1 &&
            second_reservation->id != first_reservation->id,
        "repeated wall times wait for an actual different instant");
#endif
  const auto parent = scratch / "reservation";
  const auto reserved = jobs::ReserveTimestampDirectory(parent, [&] { return *instant; });
  Check(reserved.has_value(), "reserve directory at a fixed time");
  if (!reserved) return 1;
  std::ofstream(parent / reserved->id / "keep") << "immutable";
  Check(!jobs::ReserveTimestampDirectory(parent, [&] { return *instant; }),
        "frozen timestamp collision fails within the retry limit");
  Check(Slurp(parent / reserved->id / "keep") == "immutable", "collision preserves existing data");

  // Create / save / load / list.
  Job job;
  job.config_snapshot = "{\"a\":1}";
  job.transcription_model = "m1";
  Check(jobs::CreateJob(job), "CreateJob");
  Check(!job.id.empty() && !job.created.empty(), "CreateJob fills id and created");
  Check(job.tinto_version == tinto::kVersion, "CreateJob records the creating tinto version");
  Check(fs::exists(jobs::JobFile(job.id)), "job.json exists under jobs/<id>/");
  Check(jobs::JobFile(job.id) == scratch / "jobs" / job.id / "job.json", "layout");
  {
    auto loaded = jobs::LoadJob(job.id);
    Check(loaded && loaded->id == job.id && loaded->config_snapshot == "{\"a\":1}" &&
              loaded->transcription_model == "m1",
          "load returns what create wrote");
  }
  Check(!jobs::LoadJob("does-not-exist"), "missing job -> nullopt");
  Job second;
  Check(jobs::CreateJob(second) && second.id != job.id, "second job gets a distinct id");
  {
    auto ids = jobs::ListJobIds();
    Check(ids == std::vector<std::string>{job.id, second.id}, "list sorted, 2 jobs");
    Job older;
    older.id = "20201219T120000Z-ab12cd90";
    older.created = "2020-12-19T12:00:00Z";
    fs::create_directory(jobs::JobDir(older.id));
    Check(jobs::SaveJob(older), "save legacy job");
    Check(jobs::ListJobIds() == std::vector<std::string>{older.id, job.id, second.id},
          "mixed job IDs ordered by stored UTC creation time");
    Check(jobs::LoadJob(older.id).has_value(), "legacy job remains readable");
  }

  {
    std::set<std::string> ids;
    std::atomic<bool> all_created{true};
    std::mutex mutex;
    std::vector<std::thread> threads;
    for (int i = 0; i < 16; ++i) {
      threads.emplace_back([&] {
        Job concurrent;
        if (!jobs::CreateJob(concurrent)) {
          all_created = false;
          return;
        }
        std::lock_guard<std::mutex> guard(mutex);
        ids.insert(concurrent.id);
      });
    }
    for (auto& thread : threads) thread.join();
    Check(all_created && ids.size() == 16, "concurrent jobs get unique directories");
  }

  // Crash mid-write: a leftover (partial) temp file must not affect the
  // previous valid job.json, and the next save must succeed and replace it.
  Check(TransitionStage(job, Stage::kRecord, JobState::kRunning), "record running");
  job.record.percent = 33.0;
  Check(jobs::SaveJob(job), "save v2");
  const std::string before = Slurp(jobs::JobFile(job.id));
  {
    std::ofstream tmp(jobs::TempPathFor(jobs::JobFile(job.id)), std::ios::binary);
    tmp << "{\"version\": 1, \"id\": \"trunc";  // torn write
  }
  Check(Slurp(jobs::JobFile(job.id)) == before, "leftover temp leaves job.json byte-identical");
  {
    auto l = jobs::LoadJob(job.id);
    Check(l && l->record.state == JobState::kRunning && l->record.percent == 33.0,
          "previous valid state still loads after a crash");
  }
  job.record.percent = 66.0;
  Check(jobs::SaveJob(job), "save over a stale temp file");
  {
    auto l = jobs::LoadJob(job.id);
    Check(l && l->record.percent == 66.0, "new state loads");
    Check(!fs::exists(jobs::TempPathFor(jobs::JobFile(job.id))), "no temp file left behind");
  }

  // Failed write (temp path unusable): previous file survives, save reports failure.
  {
    const fs::path target = scratch / "atomic.txt";
    Check(jobs::WriteFileAtomic(target, "one"), "atomic write 1");
    fs::create_directory(jobs::TempPathFor(target));  // fopen on a directory fails
    Check(!jobs::WriteFileAtomic(target, "two"), "write fails when temp is unusable");
    Check(Slurp(target) == "one", "failed write keeps previous content");
    fs::remove(jobs::TempPathFor(target));
    Check(jobs::WriteFileAtomic(target, "three") && Slurp(target) == "three",
          "write works again");
  }

  // A corrupt job.json is rejected, not half-parsed.
  {
    std::ofstream(jobs::JobFile(second.id), std::ios::binary | std::ios::trunc) << "{oops";
    Check(!jobs::LoadJob(second.id), "corrupt job.json -> nullopt");
  }

  // Readers and writers of job.json run side by side (status while a worker updates progress): every
  // save succeeds and every load sees a complete file, on Windows too, where an open reader can block
  // the rename that replaces the file.
  {
    std::atomic<bool> stop{false};
    std::atomic<int> reads{0}, bad_reads{0};
    std::thread reader([&] {
      while (!stop) {
        ++reads;
        if (!jobs::LoadJob(job.id)) ++bad_reads;
      }
    });
    int failed_saves = 0;
    for (int i = 0; i < 600; ++i) {
      job.record.percent = static_cast<double>(i % 100);
      if (!jobs::SaveJob(job)) ++failed_saves;
    }
    stop = true;
    reader.join();
    Check(reads > 0, "the reader ran");
    Check(failed_saves == 0, "no save fails while a reader polls job.json");
    Check(bad_reads == 0, "no load fails while a writer replaces job.json");
  }

  // Stage locks.
  {
    auto l1 = jobs::StageLock::TryAcquire(job.id, Stage::kTranscribe);
    Check(l1 != nullptr, "first lock acquired");
    Check(jobs::StageLock::TryAcquire(job.id, Stage::kTranscribe) == nullptr,
          "second lock on the same stage refused");
    auto other_stage = jobs::StageLock::TryAcquire(job.id, Stage::kDiarize);
    Check(other_stage != nullptr, "different stage independent");
    auto other_job = jobs::StageLock::TryAcquire(second.id, Stage::kTranscribe);
    Check(other_job != nullptr, "same stage of another job independent");
    l1.reset();
    auto l2 = jobs::StageLock::TryAcquire(job.id, Stage::kTranscribe);
    Check(l2 != nullptr, "lock reusable after release");
  }

#ifndef _WIN32
  // Cross-process: a child holds the lock; parent is refused; killing the
  // child releases it.
  {
    int ready[2];
    Check(pipe(ready) == 0, "pipe");
    const pid_t pid = fork();
    if (pid == 0) {
      auto held = jobs::StageLock::TryAcquire(job.id, Stage::kRecord);
      const char c = held ? 'y' : 'n';
      (void)!write(ready[1], &c, 1);
      pause();
      _exit(0);
    }
    char c = 0;
    Check(read(ready[0], &c, 1) == 1 && c == 'y', "child acquired lock");
    Check(jobs::StageLock::TryAcquire(job.id, Stage::kRecord) == nullptr,
          "lock held by another process refuses");
    kill(pid, SIGKILL);
    waitpid(pid, nullptr, 0);
    Check(jobs::StageLock::TryAcquire(job.id, Stage::kRecord) != nullptr,
          "lock released when the holder dies");
    close(ready[0]);
    close(ready[1]);
  }
#endif

  fs::remove_all(scratch, ec);
  if (failures != 0) return 1;
  std::cout << "job-store ok\n";
  return 0;
}

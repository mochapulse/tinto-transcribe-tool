#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <thread>

#include "tinto/job_store.hpp"
#include "tinto/paths.hpp"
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

  // IDs: unique, sortable by time.
  {
    std::set<std::string> seen;
    for (int i = 0; i < 2000; ++i) seen.insert(jobs::NewJobId());
    Check(seen.size() == 2000, "2000 ids are unique");
    const auto t0 = std::chrono::system_clock::now();
    const auto a = jobs::NewJobId(t0);
    const auto b = jobs::NewJobId(t0 + std::chrono::seconds(1));
    const auto c = jobs::NewJobId(t0 + std::chrono::hours(48));
    Check(a < b && b < c, "ids sort chronologically");
  }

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
    Check(ids.size() == 2 && std::is_sorted(ids.begin(), ids.end()), "list sorted, 2 jobs");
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

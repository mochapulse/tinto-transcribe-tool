// Concurrent job.json updates from several processes (D13: every stage worker is
// its own process). Each child increments the committed-frames counter many
// times; a lost update (two workers loading the same job.json) would make the
// final total smaller. POSIX only: the test forks the workers.
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

int main(int argc, char** argv) {
  if (argc < 2) return 2;
#ifdef _WIN32
  std::cout << "skipped: needs fork\n";
  return 0;
#else
  const fs::path home = argv[1];
  fs::remove_all(home);
  fs::create_directories(home);
  setenv("TINTO_HOME", home.c_str(), 1);

  tinto::Job job;
  if (!tinto::jobs::CreateJob(job)) return 1;
  constexpr int kWorkers = 4;
  constexpr int kIncrements = 150;

  pid_t children[kWorkers];
  for (int w = 0; w < kWorkers; ++w) {
    children[w] = fork();
    if (children[w] < 0) return 1;
    if (children[w] == 0) {
      for (int i = 0; i < kIncrements; ++i) {
        const bool ok = tinto::jobs::UpdateJob(job.id, [](tinto::Job& j) {
          ++j.committed_frames;
          return true;
        });
        if (!ok) _exit(3);
      }
      _exit(0);
    }
  }
  int failures = 0;
  for (int w = 0; w < kWorkers; ++w) {
    int status = 0;
    waitpid(children[w], &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
      std::cerr << "FAIL: worker " << w << " could not update job.json\n";
      ++failures;
    }
  }
  const auto loaded = tinto::jobs::LoadJob(job.id);
  const std::uint64_t expected = static_cast<std::uint64_t>(kWorkers) * kIncrements;
  if (!loaded || loaded->committed_frames != expected) {
    std::cerr << "FAIL: expected " << expected << " updates, job.json holds "
              << (loaded ? loaded->committed_frames : 0) << "\n";
    ++failures;
  }
  fs::remove_all(home);
  return failures == 0 ? 0 : 1;
#endif
}

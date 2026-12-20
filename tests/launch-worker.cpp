// LaunchWorker with a worker that ends before the launcher's first readiness poll. A worker that
// completes with exit code 0 was started (as fork() reports on POSIX); on Windows a worker that
// exits with an error during startup is a failed launch. The test re-runs itself as the worker.
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

#include "tinto/daemon.hpp"

namespace fs = std::filesystem;
using namespace tinto;

int main(int argc, char** argv) {
  if (argc >= 2 && std::string(argv[1]) == "--worker") return std::atoi(argv[2]);  // the worker
  if (argc < 2) return 2;
  const fs::path dir = argv[1];
  fs::remove_all(dir);
  fs::create_directories(dir);
  int failures = 0;
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << "\n";
      ++failures;
    }
  };

  WorkerLaunch ok;
  ok.executable = fs::absolute(argv[0]);
  ok.args = {"--worker", "0"};
  ok.log_path = dir / "ok.log";
  ok.ready = [](std::int32_t) { return false; };  // never ready: only the exit can decide
  const auto started = LaunchWorker(ok);
  check(started.status == LaunchStatus::kStarted,
        "a worker that completes with exit code 0 counts as started: " + started.error);
  check(started.pid > 0, "the started worker has a PID");

#ifdef _WIN32
  WorkerLaunch bad = ok;
  bad.args = {"--worker", "3"};
  bad.log_path = dir / "bad.log";
  const auto failed = LaunchWorker(bad);
  check(failed.status == LaunchStatus::kFailed && failed.pid == 0 &&
            failed.error.find("worker exited during startup") != std::string::npos,
        "a worker that exits with an error during startup is a failed launch");
#endif

  if (failures == 0) std::cout << "launch-worker: all checks passed\n";
  return failures == 0 ? 0 : 1;
}

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace tinto {

// A detached worker process: `executable args...` with stdout and stderr appended to
// `log_path` and no terminal. The caller names the executable (the sibling `tinto`); a
// worker never re-runs the current command line.
struct WorkerLaunch {
  std::filesystem::path executable;
  std::vector<std::string> args;  // argv[1..]
  std::filesystem::path log_path;
  // Windows only: the launcher waits until `ready(pid)` is true (default: the global PID
  // file names the worker).
  std::function<bool(std::int32_t)> ready;
  // When set, this file holds the worker's PID before the worker runs any code, so that a
  // worker that dies at any point of its start can still be told apart from one not launched.
  std::filesystem::path marker;
};

enum class LaunchStatus {
  kFailed,    // not launched, or it died during startup; see `error`
  kStarted,   // the worker process exists (Windows: it also published itself)
  kStarting,  // Windows only: launched but not published within the wait
};

struct LaunchResult {
  LaunchStatus status = LaunchStatus::kFailed;
  std::int32_t pid = 0;
  std::string error;
};

// Starts the worker detached from this process and returns without waiting for it to
// finish. Prints nothing.
LaunchResult LaunchWorker(const WorkerLaunch& launch);

// Own the state for one worker process. Destruction unpublishes the worker
// and releases the instance lock, including on startup failure.
//
// The default worker is the recorder: one per machine (instance lock) published
// in <state>/tinto.pid. A stage worker passes the PID file of its job stage
// (see job_process.hpp); it takes no machine-wide lock because the stage lock of
// the job already keeps one worker per stage. Both listen for the same graceful
// stop request (SIGTERM, or the named pipe on Windows).
class WorkerControl {
 public:
  WorkerControl();
  explicit WorkerControl(std::filesystem::path pid_file);
  ~WorkerControl();
  WorkerControl(const WorkerControl&) = delete;
  WorkerControl& operator=(const WorkerControl&) = delete;

  bool Acquire();
  bool Publish();
  bool StopRequested() const;
  bool CancelRequested() const;

 private:
  struct State;
  std::unique_ptr<State> state_;
  std::filesystem::path pid_file_;
  bool stage_worker_ = false;
};

// Read the PID from the PID file. Returns 0 if missing or malformed.
std::int32_t ReadPid();

// Check if the published worker with this PID is active.
bool IsProcessAlive(std::int32_t pid);

// Whether the process exists at all, published or not (on Windows a worker that is still
// starting is not "alive" yet).
bool ProcessExists(std::int32_t pid);

std::int32_t CurrentProcessIdentifier();

// Request graceful shutdown. Prints an error and returns false on failure.
bool SendStop(std::int32_t pid);

}  // namespace tinto

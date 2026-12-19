#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace tinto {

enum class DaemonizeResult { kChild, kParent, kError };

// Detach the worker from the terminal. On failure print an error and return kError.
// `log_path` receives stdout+stderr of the daemon. `label` prefixes the messages
// ("<label>: worker started (PID n)"). On Windows the worker is a re-exec of this
// command line plus `--foreground`; the launcher waits until `ready(pid)` is true
// (default: the global PID file names the worker).
DaemonizeResult Daemonize(const std::filesystem::path& log_path,
                          const std::string& label = "record",
                          const std::function<bool(std::int32_t)>& ready = {});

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

// Request graceful shutdown. Prints an error and returns false on failure.
bool SendStop(std::int32_t pid);

}  // namespace tinto

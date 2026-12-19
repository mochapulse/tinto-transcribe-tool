#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>

#include "tinto/job.hpp"

// Each stage worker of a job is its own process (D13). Its PID is published in
// the job directory as <job>/<stage>.pid so that any other process (the
// orchestrator CLI) can tell whether the stage is really running and signal that
// worker alone. A stage whose job.json says `running` but whose worker is gone
// was interrupted (crash, kill, reboot) and can be resumed.
namespace tinto::jobs {

std::filesystem::path StagePidPath(const std::string& job_id, Stage stage);

// PID published for the stage, or 0 when there is none or it is malformed.
std::int32_t ReadStagePid(const std::string& job_id, Stage stage);

// True when a worker process that published a PID for this stage is alive.
bool IsStageWorkerAlive(const std::string& job_id, Stage stage);

// Ask the stage's worker (and only that worker) to stop gracefully. Returns false
// when no live worker is published or the request could not be delivered.
bool RequestStageStop(const std::string& job_id, Stage stage);

// Wait until the stage's worker is gone. Returns false on timeout.
bool WaitStageWorkerExit(const std::string& job_id, Stage stage,
                         std::chrono::milliseconds timeout);

// Publishes the current process as the stage's worker for its lifetime
// (record only; other stage workers publish through WorkerControl).
class StagePidFile {
 public:
  StagePidFile(const std::string& job_id, Stage stage);
  ~StagePidFile();
  StagePidFile(const StagePidFile&) = delete;
  StagePidFile& operator=(const StagePidFile&) = delete;
  bool ok() const { return ok_; }

 private:
  std::filesystem::path path_;
  bool ok_ = false;
};

}  // namespace tinto::jobs

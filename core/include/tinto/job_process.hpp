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

// <job>/<stage>.worker names the process that is to run a stage, from before it starts until it
// ends normally: a marker whose process is gone while the stage is still pending means the worker
// died before it could start the stage.
std::filesystem::path WorkerMarkerPath(const std::string& job_id, Stage stage);
// Names this process in the marker, unless another live process is already named there.
bool ClaimWorkerMarker(const std::string& job_id, Stage stage);
// Removes the marker when it names this process.
void ReleaseWorkerMarker(const std::string& job_id, Stage stage);
bool LaunchedWorkerDied(const std::string& job_id, Stage stage);
// A worker of the stage is running, or was launched and has not ended.
bool HasLiveWorker(const std::string& job_id, Stage stage);

// <job>/<stage>.launched: a worker of this stage has run, so it is never launched again on its
// own (the user may since have deleted what it made).
void MarkStageLaunched(const std::string& job_id, Stage stage);
bool WasStageLaunched(const std::string& job_id, Stage stage);

}  // namespace tinto::jobs

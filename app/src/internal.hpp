#pragma once

// Helpers shared by the use cases of app/. Not installed, not part of the public API.
#include <filesystem>
#include <optional>
#include <string>

#include "tinto/app/types.hpp"
#include "tinto/config.hpp"
#include "tinto/job.hpp"

namespace tinto::app::internal {

tinto::Stage ToCore(Stage stage);

// Ok when the machine profile is missing or valid; otherwise a failure whose message is
// "<command>: ERROR: <profile file and key>; <fix>". Commands that read the profile call it
// first so an old-format profile stops them with a nonzero exit instead of being half-read.
Outcome ProfileGate(const std::string& command);

// IDs name a directory under jobs/, so only legacy-safe characters or the timestamp format are
// accepted (no path separators or dots).
bool ValidId(const std::string& id);

// Loads a job for a command. On failure sets `error` to the complete message:
// "<command>: job <id> not found", or an ERROR with the removal command when its job.json
// has an unsupported format version.
std::optional<tinto::Job> FindJob(const std::string& command, const std::string& id,
                                  std::string& error);

// A stage that job.json calls `running` while its worker process is gone was interrupted
// (crash, kill, reboot). It is reported as failed and can be resumed.
StageView ViewOf(const tinto::Job& job, tinto::Stage stage);
JobSummary SummaryOf(const tinto::Job& job);
bool AutomaticProcessing(const tinto::Job& job);
bool ReadyForAutomaticDiarization(const tinto::Job& job);
// Returns true when the stage was still pending and is now recorded as failed.
bool ReportStageLaunchFailure(const std::string& id, tinto::Stage stage, const Outcome& outcome);
// True once per completion of the whole job, across processes: the runs that completed it are
// remembered in <job>/alerted.
bool ClaimCompletionAlert(const std::string& id);

// True once per interrupted worker of a stage, across processes: the crash already announced is
// remembered in <job>/<stage>.interrupted.
bool ClaimInterruptedAlert(const std::string& id, tinto::Stage stage);

// Percent with `decimals` digits and a trailing '%'.
std::string Percent(double percent, int decimals);

// Config seen by a stage: the flag over the profile over the built-in default.
tinto::Config StageConfig(const std::string& model_flag);

// Environment variables travel to detached workers (a fresh process on every platform).
std::string TakeEnv(const char* name);
void SetEnv(const char* name, const std::string& value);

// The executable that runs detached stage workers: `override_path` when set, else the
// `tinto` executable next to the running one. Empty `error` on success.
std::filesystem::path WorkerExecutable(const std::filesystem::path& override_path,
                                       std::string& error);

}  // namespace tinto::app::internal

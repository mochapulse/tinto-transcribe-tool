#pragma once

#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

#include "tinto/app/services.hpp"
#include "tinto/app/types.hpp"

// The application layer: one use case per command. Each takes a plain request and returns a
// plain result; none reads argv, prints or exits. Entrypoints (cli, a future UI or IPC
// server, the sandbox) own presentation. Dependency rule: core <- app <- cli, ui, sandbox.
namespace tinto::app {

// Callbacks a long-running use case calls while it works. All optional.
struct Progress {
  // The job a recording writes to exists (called before a long recording starts).
  std::function<void(const std::string& job_id)> job_created;
  // Free-form progress lines of init and calibrate.
  std::ostream* log = nullptr;
  // A non-fatal problem worth showing (for example an unusable bench table).
  std::function<void(const std::string& warning)> warning;
};

class App {
 public:
  explicit App(Services services);

  // Creates a job and records into it (or into `request.job_id`), detached unless
  // `request.foreground`.
  RecordResult Record(const RecordRequest& request, const Progress& progress = {});

  JobsResult ListJobs();
  StatusResult Status(const StatusRequest& request);
  RenameResult Rename(const RenameRequest& request);
  RunsResult Runs(const RunsRequest& request);
  // The input devices a recording can select. Opens none.
  DevicesResult Devices();

  // Move a job, or its transcripts or audio, to the trash and back. Refused while a worker of
  // the job is active.
  TrashResult Delete(const DeleteRequest& request);
  TrashResult Restore(const RestoreRequest& request);
  TrashListResult ListTrash();
  // Removes trash entries older than 15 days. Entrypoints call it on every command. Returns
  // warnings.
  std::vector<std::string> PurgeTrash();

  // `start` runs a pending or complete stage, `resume` a paused or failed one. Unless
  // `request.foreground` the stage runs in a detached worker (the sibling `tinto`).
  StageResult StartStage(const StageRequest& request, const Progress& progress = {});
  StageResult ResumeStage(const StageRequest& request, const Progress& progress = {});
  StopResult StopStage(const StopRequest& request);

  AlignResult Align(const AlignRequest& request);

  // `tinto init` / `tinto calibrate`: detect the hardware, pick and fetch the transcription
  // model, write the profile. InstallModels then fetches the support models of `init`.
  SetupResult Setup(const SetupRequest& request, const Progress& progress = {});
  // The whole of `tinto init`: Setup and then, unless models are skipped or it is a calibration
  // only, InstallModels.
  SetupResult Init(const SetupRequest& request, const Progress& progress = {});
  CudaSetupResult SetupCuda(const CudaSetupRequest& request, const Progress& progress = {});
  Outcome InstallModels(const Progress& progress = {});

  HealthResult Health(const HealthRequest& request);

 private:
  StageResult StartOrResume(const char* verb, const StageRequest& request,
                            const Progress& progress);
  StageResult RunWorker(const char* verb, const StageRequest& request, const ResolvedModel& model);
  RecordResult RecordJob(const RecordRequest& request, const Progress& progress);
  void StartCompanion();
  // After a worker's stage ended: announces its failure, or the completion of the whole job.
  void AlertStageEnd(const std::string& job_id, Stage stage);
  // Records that an automatic stage could not be launched, and announces it.
  void ReportLaunchFailure(const std::string& job_id, Stage stage, const Outcome& outcome);

  // Run by the commands that read a job. Finishes a stage whose worker died before starting it,
  // announces interrupted stages and, with `launch`, starts the automatic stage that an
  // interrupted recording never started.
  void Recover(const std::string& job_id, bool launch);
  // Announces, once, each stage of the job found interrupted (Linux; the Windows tray does this).
  void AlertInterrupted(const JobSummary& job);

  Services services_;
};

}  // namespace tinto::app

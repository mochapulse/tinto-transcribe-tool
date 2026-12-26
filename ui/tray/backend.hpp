// The tray's connection to tinto: `tinto serve` children on their own threads. One polls the job
// state; the others run commands, one each for jobs, for starting and stopping a recording, for
// setup (which can take minutes) and for health and doctor, because a server answers one request
// at a time. No window code here.
#pragma once

#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "panel/model.hpp"
#include "tinto/app/alerts.hpp"
#include "tinto/app/client.hpp"
#include "tinto/app/job_view.hpp"

namespace tinto::tray {

class ServeProcess;

// A job of the list. `seconds` is its audio length; 0 while it is not read yet or unknown.
struct JobEntry {
  client::JobView view;
  double seconds = 0.0;
  bool audio_deleted = false;
};

// A start, resume or stop of a stage that is not yet seen in the job list.
struct StageCommand {
  std::string job_id;
  app::Stage stage = app::Stage::kTranscribe;
};

struct Snapshot {
  client::JobView view;
  std::vector<JobEntry> jobs;        // newest first
  std::vector<std::string> devices;  // input names, read when the panel is watched
  double recorded_seconds = 0.0;  // length of the shown job's audio, when it is not recording
  app::RunsResult runs;             // of the viewed job
  app::TrashListResult trash;       // read while asked for
  bool trash_read = false;
  std::vector<std::string> restoring;  // trash IDs of restores not yet seen in the lists
  std::filesystem::path transcript;  // the viewed job's newest transcript file; empty without one
  std::vector<StageCommand> pending;
  std::string notice;             // what the last command did, when it says something
  std::string error;              // the last failed command, or why tinto cannot be reached
  bool ready = false;             // the job list was read at least once
  Task task = Task::kNone;        // the running Setup task
  Task done_task = Task::kNone;   // the last one that ended
  std::vector<std::string> task_lines;  // the latest progress lines of the running or last task
  std::string task_error;               // why the last task failed
  std::optional<app::SetupResult> setup;     // of the last setup or calibration that worked
  std::optional<app::CudaSetupResult> cuda;  // the last CUDA report
  bool checking = false;                     // health or doctor runs
  std::optional<app::HealthResult> health;   // the last report
  bool health_detailed = false;              // it is doctor's
};

class Backend {
 public:
  // `tinto` is the executable to serve from. `changed` is called from the backend threads.
  Backend(std::filesystem::path tinto, std::string version, std::function<void()> changed);
  // Ends a running setup or check at once, waits briefly for a running command, then ends the
  // children. Recording and processing go on.
  ~Backend();
  Backend(const Backend&) = delete;
  Backend& operator=(const Backend&) = delete;

  Snapshot Get() const;
  std::vector<app::Alert> TakeAlerts();  // completions and failures seen since the last call
  void SetWatched(bool watched);  // a watched backend polls every second, else every 5 seconds
  void ClearError();  // the notice too
  void SetViewed(std::string job_id);  // the job whose runs are read; empty is none
  void WatchTrash(bool watch);         // the trash is listed by the polls of a watched backend

  void StartRecording(app::RecordRequest request);
  void StopRecording(std::string job_id);
  void Rename(std::string job_id, std::string name);
  void Delete(std::string job_id, app::DeleteTarget target = app::DeleteTarget::kJob);
  // Starts, or with `resume` continues, a stage of an existing job.
  void StartStage(app::StageRequest request, bool resume);
  void StopStage(std::string job_id, app::Stage stage);
  void Align(app::AlignRequest request);
  // Brings back the entry named by `request.trash_id`; `label` is what the notice calls it.
  void Restore(app::RestoreRequest request, std::string label);
  // `task` is kSetup (the full setup) or kCalibrate. Ignored while a task runs, as SetupCuda is.
  void Setup(Task task, app::SetupRequest request);
  // Without `install` it only reports; with it, it downloads and installs.
  void SetupCuda(app::CudaSetupRequest request);
  void CheckHealth(bool detailed);  // ignored while one runs

 private:
  struct Channel;
  struct Lane;
  using Command = std::function<app::Outcome(client::Client&)>;
  enum LaneId { kJobs, kRecording, kTasks, kChecks, kLanes };

  client::Client* Connect(Channel& channel, app::Outcome& outcome);
  void Run(Command command, LaneId lane = kJobs);
  void RunStage(StageCommand stage, Command command);
  bool BeginTask(Task task);
  client::Client::ProgressLine TaskProgress();
  Command HealthCommand(bool detailed);
  void Recheck();  // a basic check now, or after the one that runs
  void Poll();
  void Act(LaneId id);

  const std::filesystem::path tinto_;
  const std::string version_;
  const std::function<void()> changed_;

  mutable std::mutex mutex_;
  std::condition_variable wake_;
  Snapshot snapshot_;
  std::vector<app::Alert> alerts_;
  client::Pending pending_ = client::Pending::kNone;
  std::string started_job_;  // the job a pending start created
  std::chrono::steady_clock::time_point pending_since_;
  std::vector<std::pair<StageCommand, bool>> stages_;  // second: the command has its answer
  std::string viewed_;
  std::vector<std::pair<std::string, bool>> restores_;  // trash ID; second: it has its answer
  bool trash_wanted_ = false;
  std::string notice_;
  std::string command_error_;
  std::string connection_error_;
  bool watched_ = false;
  bool poll_now_ = false;
  bool want_devices_ = false;
  bool recheck_ = false;
  bool quit_ = false;
  int running_ = 1 + kLanes;

  std::unique_ptr<Channel> poll_channel_;
  std::array<std::unique_ptr<Lane>, kLanes> lanes_;
  std::thread poller_;
};

}  // namespace tinto::tray

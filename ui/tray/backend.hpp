// The tray's connection to tinto: two `tinto serve` children on their own threads, one that polls
// the job state and one that runs commands, so a long stop or record never stalls the other or
// the window. No window code here.
#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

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
};

class Backend {
 public:
  // `tinto` is the executable to serve from. `changed` is called from the backend threads.
  Backend(std::filesystem::path tinto, std::string version, std::function<void()> changed);
  ~Backend();  // waits briefly for a running command, then ends both children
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

 private:
  struct Channel;
  using Command = std::function<app::Outcome(client::Client&)>;

  client::Client* Connect(Channel& channel, app::Outcome& outcome);
  void Run(Command command);
  void RunStage(StageCommand stage, Command command);
  void Poll();
  void Act();

  const std::filesystem::path tinto_;
  const std::string version_;
  const std::function<void()> changed_;

  mutable std::mutex mutex_;
  std::condition_variable wake_;
  std::deque<Command> commands_;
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
  bool quit_ = false;
  int running_ = 2;

  std::unique_ptr<Channel> poll_channel_;
  std::unique_ptr<Channel> act_channel_;
  std::thread poller_;
  std::thread actor_;
};

}  // namespace tinto::tray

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

// A job of the list. `seconds` is its audio length, read for the newest jobs; 0 when unknown.
struct JobEntry {
  client::JobView view;
  double seconds = 0.0;
};

struct Snapshot {
  client::JobView view;
  std::vector<JobEntry> jobs;        // newest first
  std::vector<std::string> devices;  // input names, read when the panel is watched
  double recorded_seconds = 0.0;  // length of the shown job's audio, when it is not recording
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
  void ClearError();

  void StartRecording(app::RecordRequest request);
  void StopRecording(std::string job_id);
  void Rename(std::string job_id, std::string name);
  void Delete(std::string job_id);

 private:
  struct Channel;
  using Command = std::function<app::Outcome(client::Client&)>;

  client::Client* Connect(Channel& channel, app::Outcome& outcome);
  void Run(Command command);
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

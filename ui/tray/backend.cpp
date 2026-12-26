#include "backend.hpp"

#include <windows.h>

#include <ctime>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

namespace tinto::tray {

namespace {

constexpr auto kStartTimeout = std::chrono::seconds(40);
constexpr auto kQuitTimeout = std::chrono::seconds(5);
// Audio lengths read per poll, so that a long list never holds back the job state.
constexpr std::size_t kLengthsPerPoll = 8;
constexpr auto kLengthsPause = std::chrono::milliseconds(50);

// The newest transcript file of all runs, plain or aligned, whichever run is the latest: the one
// written or aligned last is the one to read. On equal times the aligned one.
std::filesystem::path TranscriptOf(const app::RunsResult& runs) {
  std::filesystem::path newest;
  std::filesystem::file_time_type newest_time{};
  for (const auto* list : {&runs.transcribe, &runs.diarize}) {
    for (const auto& run : *list) {
      if (run.path.empty()) continue;
      const auto path = std::filesystem::u8path(run.path);
      std::error_code ec;
      const auto time = std::filesystem::last_write_time(path, ec);
      if (ec) continue;
      if (newest.empty() || time >= newest_time) {
        newest = path;
        newest_time = time;
      }
    }
  }
  return newest;
}

// A listed job as the tracker sees it on its own, past the grace periods that only concern the
// job being started or handed to the next stage.
client::JobView Settled(const app::JobSummary& job) {
  client::JobTracker tracker;
  const std::vector<app::JobSummary> one{job};
  tracker.Update(one, client::Pending::kNone, 0);
  return tracker.Update(one, client::Pending::kNone,
                        client::kInterruptedGraceMs + client::kHandoffGraceMs);
}

void Close(HANDLE& handle) {
  if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
  handle = nullptr;
}

}  // namespace

// A `tinto serve` child on pipes. Kill() may be called from another thread. With `tree` its own
// children end with it: a killed setup must not leave a download running. Not for the servers
// that start workers, which outlive the tray.
class ServeProcess : public client::ITransport {
 public:
  ~ServeProcess() override {
    Close(input_);  // end of file: the server exits
    if (process_ && WaitForSingleObject(process_, 2000) == WAIT_TIMEOUT) Kill();
    Close(output_);
    Close(process_);
    Close(job_);
  }

  bool Start(const std::filesystem::path& tinto, bool tree) {
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE child_in = nullptr, child_out = nullptr;
    if (!CreatePipe(&child_in, &input_, &inherit, 0) ||
        !CreatePipe(&output_, &child_out, &inherit, 0)) {
      Close(child_in);
      return false;
    }
    SetHandleInformation(input_, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(output_, HANDLE_FLAG_INHERIT, 0);
    const auto logs = client::DataDir() / "logs";
    std::error_code ec;
    std::filesystem::create_directories(logs, ec);
    HANDLE child_err = CreateFileW((logs / "tinto.log").c_str(), FILE_APPEND_DATA,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
    if (child_err == INVALID_HANDLE_VALUE) {
      child_err = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                              OPEN_EXISTING, 0, nullptr);
    }

    // Only these three handles reach the child.
    HANDLE inherited[] = {child_in, child_out, child_err};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> buffer(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer.data());
    bool ok = InitializeProcThreadAttributeList(list, 1, 0, &size) != FALSE;
    if (ok) {
      ok = UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
                                     sizeof inherited, nullptr, nullptr) != FALSE;
      STARTUPINFOEXW startup{};
      startup.StartupInfo.cb = sizeof startup;
      startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
      startup.StartupInfo.hStdInput = child_in;
      startup.StartupInfo.hStdOutput = child_out;
      startup.StartupInfo.hStdError = child_err;
      startup.lpAttributeList = list;
      std::wstring command = L"\"" + tinto.wstring() + L"\" serve";
      PROCESS_INFORMATION info{};
      ok = ok && CreateProcessW(tinto.c_str(), command.data(), nullptr, nullptr, TRUE,
                                CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED,
                                nullptr, tinto.parent_path().c_str(), &startup.StartupInfo, &info);
      if (ok) {
        if (tree) {
          job_ = CreateJobObjectW(nullptr, nullptr);
          JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
          limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
          if (!job_ ||
              !SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits,
                                       sizeof limits) ||
              !AssignProcessToJobObject(job_, info.hProcess)) {
            Close(job_);  // the server alone can still be ended
          }
        }
        ResumeThread(info.hThread);
        CloseHandle(info.hThread);
        process_ = info.hProcess;
      }
      DeleteProcThreadAttributeList(list);
    }
    Close(child_in);
    Close(child_out);
    Close(child_err);
    return ok;
  }

  void Kill() {
    if (job_) TerminateJobObject(job_, 1);
    if (process_) TerminateProcess(process_, 1);
  }

  bool WriteLine(const std::string& line) override {
    const std::string text = line + "\n";
    std::size_t sent = 0;
    while (sent < text.size()) {
      DWORD written = 0;
      if (!WriteFile(input_, text.data() + sent, static_cast<DWORD>(text.size() - sent), &written,
                     nullptr)) {
        return false;
      }
      sent += written;
    }
    return true;
  }

  bool ReadLine(std::string& line) override {
    for (;;) {
      if (const auto end = pending_.find('\n'); end != std::string::npos) {
        line = pending_.substr(0, end);
        pending_.erase(0, end + 1);
        return true;
      }
      char chunk[4096];
      DWORD read = 0;
      if (!ReadFile(output_, chunk, sizeof chunk, &read, nullptr) || read == 0) return false;
      pending_.append(chunk, read);
    }
  }

 private:
  HANDLE input_ = nullptr;
  HANDLE output_ = nullptr;
  HANDLE process_ = nullptr;
  HANDLE job_ = nullptr;
  std::string pending_;
};

struct Backend::Channel {
  std::mutex mutex;  // guards `process` and `closed` against Kill() from the destructor
  std::unique_ptr<ServeProcess> process;
  std::unique_ptr<client::Client> client;
  bool closed = false;  // no server is started any more
  bool tree = false;    // see ServeProcess

  void Kill() {
    std::lock_guard lock(mutex);
    closed = true;
    if (process) process->Kill();
  }
};

struct Backend::Lane {
  Channel channel;
  std::deque<Command> commands;
  std::thread thread;
};

Backend::Backend(std::filesystem::path tinto, std::string version, std::function<void()> changed)
    : tinto_(std::move(tinto)),
      version_(std::move(version)),
      changed_(std::move(changed)),
      poll_channel_(std::make_unique<Channel>()) {
  for (auto& lane : lanes_) lane = std::make_unique<Lane>();
  lanes_[kTasks]->channel.tree = lanes_[kChecks]->channel.tree = true;
  poller_ = std::thread([this] { Poll(); });
  for (int i = 0; i < kLanes; ++i) {
    lanes_[static_cast<std::size_t>(i)]->thread =
        std::thread([this, i] { Act(static_cast<LaneId>(i)); });
  }
}

Backend::~Backend() {
  {
    std::lock_guard lock(mutex_);
    quit_ = true;
    wake_.notify_all();
  }
  // A setup or a check can take minutes and nothing is lost by ending it now.
  lanes_[kTasks]->channel.Kill();
  lanes_[kChecks]->channel.Kill();
  {
    std::unique_lock lock(mutex_);
    wake_.wait_for(lock, kQuitTimeout, [this] { return running_ == 0; });
  }
  // A call still blocked ends with its server.
  poll_channel_->Kill();
  for (auto& lane : lanes_) lane->channel.Kill();
  poller_.join();
  for (auto& lane : lanes_) lane->thread.join();
}

Snapshot Backend::Get() const {
  std::lock_guard lock(mutex_);
  return snapshot_;
}

std::vector<app::Alert> Backend::TakeAlerts() {
  std::lock_guard lock(mutex_);
  return std::exchange(alerts_, {});
}

void Backend::SetWatched(bool watched) {
  std::lock_guard lock(mutex_);
  watched_ = watched;
  poll_now_ = poll_now_ || watched;
  want_devices_ = want_devices_ || watched;
  wake_.notify_all();
}

void Backend::ClearError() {
  std::lock_guard lock(mutex_);
  command_error_.clear();
  notice_.clear();
  snapshot_.notice.clear();
  snapshot_.error = connection_error_;
}

void Backend::SetViewed(std::string job_id) {
  std::lock_guard lock(mutex_);
  if (viewed_ == job_id) return;
  viewed_ = std::move(job_id);
  notice_.clear();
  snapshot_.notice.clear();
  poll_now_ = true;
  wake_.notify_all();
}

void Backend::WatchTrash(bool watch) {
  std::lock_guard lock(mutex_);
  if (trash_wanted_ == watch) return;
  trash_wanted_ = watch;
  // A list from an earlier visit is not shown as current.
  snapshot_.trash = {};
  snapshot_.trash_read = false;
  poll_now_ = true;
  wake_.notify_all();
}

void Backend::Run(Command command, LaneId lane) {
  std::lock_guard lock(mutex_);
  if (lane == kJobs || lane == kRecording) {
    command_error_.clear();
    notice_.clear();
    snapshot_.notice.clear();
    snapshot_.error = connection_error_;
  }
  lanes_[lane]->commands.push_back(std::move(command));
  wake_.notify_all();
}

void Backend::StartRecording(app::RecordRequest request) {
  {
    std::lock_guard lock(mutex_);
    if (pending_ != client::Pending::kNone) return;
    pending_ = client::Pending::kStart;
    pending_since_ = std::chrono::steady_clock::now();
    started_job_.clear();
  }
  Run([this, request = std::move(request)](client::Client& client) {
    const auto result = client.Record(request);
    std::lock_guard lock(mutex_);
    if (result.outcome.ok()) {
      started_job_ = result.job_id;  // pending until the poller sees it recording
    } else {
      pending_ = client::Pending::kNone;
    }
    return result.outcome;
  }, kRecording);
}

void Backend::StopRecording(std::string job_id) {
  {
    std::lock_guard lock(mutex_);
    if (pending_ != client::Pending::kNone) return;
    pending_ = client::Pending::kStop;
    pending_since_ = std::chrono::steady_clock::now();
  }
  Run([this, job_id = std::move(job_id)](client::Client& client) {
    const auto result = client.StopRecording(job_id);
    std::lock_guard lock(mutex_);
    pending_ = client::Pending::kNone;
    return result.outcome;
  }, kRecording);
}

void Backend::Rename(std::string job_id, std::string name) {
  Run([job_id = std::move(job_id), name = std::move(name)](client::Client& client) {
    return client.Rename(job_id, name).outcome;
  });
}

void Backend::Delete(std::string job_id, app::DeleteTarget target) {
  Run([job_id = std::move(job_id), target](client::Client& client) {
    return client.Delete(job_id, target).outcome;
  });
}

// Marks the stage until a poll that began after the answer has shown its effect.
void Backend::RunStage(StageCommand stage, Command command) {
  {
    std::lock_guard lock(mutex_);
    for (const auto& [other, done] : stages_) {
      if (other.job_id == stage.job_id && other.stage == stage.stage) return;
    }
    stages_.push_back({stage, false});
    snapshot_.pending.push_back(stage);
  }
  Run([this, stage, command = std::move(command)](client::Client& client) {
    const auto outcome = command(client);
    std::lock_guard lock(mutex_);
    for (auto& [other, done] : stages_) {
      if (other.job_id == stage.job_id && other.stage == stage.stage) done = true;
    }
    return outcome;
  });
}

void Backend::StartStage(app::StageRequest request, bool resume) {
  const StageCommand stage{request.job_id, request.stage};
  RunStage(stage, [request = std::move(request), resume](client::Client& client) {
    return (resume ? client.Resume(request) : client.Start(request)).outcome;
  });
}

void Backend::StopStage(std::string job_id, app::Stage stage) {
  RunStage({job_id, stage}, [job_id, stage](client::Client& client) {
    return client.Stop({job_id, stage}).outcome;
  });
}

void Backend::Align(app::AlignRequest request) {
  Run([this, request = std::move(request)](client::Client& client) {
    const auto result = client.Align(request);
    if (result.outcome.ok()) {
      // An alignment that changed nothing leaves the file as it was: date it now, so that it is
      // the one "open" gives.
      std::error_code ec;
      std::filesystem::last_write_time(std::filesystem::u8path(result.aligned_path),
                                       std::filesystem::file_time_type::clock::now(), ec);
      std::lock_guard lock(mutex_);
      notice_ = "Aligned: " + std::to_string(result.speakers) +
                (result.speakers == 1 ? " speaker" : " speakers");
    }
    return result.outcome;
  });
}

void Backend::Restore(app::RestoreRequest request, std::string label) {
  const std::string entry = request.trash_id.value_or(std::string());
  {
    std::lock_guard lock(mutex_);
    for (const auto& [other, done] : restores_) {
      if (other == entry) return;
    }
    restores_.push_back({entry, false});
    snapshot_.restoring.push_back(entry);
  }
  Run([this, request = std::move(request), label = std::move(label), entry](
          client::Client& client) {
    const auto result = client.Restore(request);
    std::lock_guard lock(mutex_);
    for (auto& [other, done] : restores_) {
      if (other == entry) done = true;
    }
    if (result.outcome.ok()) notice_ = "Restored " + label;
    return result.outcome;
  });
}

bool Backend::BeginTask(Task task) {
  std::lock_guard lock(mutex_);
  if (snapshot_.task != Task::kNone) return false;
  snapshot_.task = task;
  snapshot_.task_lines.clear();
  snapshot_.task_error.clear();
  if (task == Task::kCudaCheck) {
    snapshot_.cuda.reset();
  } else if (task != Task::kCudaInstall) {
    snapshot_.setup.reset();
  }
  return true;
}

// Keeps the latest lines only: the panel has room for a few.
client::Client::ProgressLine Backend::TaskProgress() {
  return [this](const std::string& line) {
    {
      std::lock_guard lock(mutex_);
      auto& lines = snapshot_.task_lines;
      lines.push_back(line);
      if (lines.size() > 3) lines.erase(lines.begin());
    }
    changed_();
  };
}

void Backend::Setup(Task task, app::SetupRequest request) {
  if (!BeginTask(task)) return;
  Run([this, task, request = std::move(request)](client::Client& client) {
    const auto result = task == Task::kSetup ? client.Init(request, TaskProgress())
                                             : client.Calibrate(request, TaskProgress());
    {
      std::lock_guard lock(mutex_);
      if (result.outcome.ok()) snapshot_.setup = result;
    }
    Recheck();  // the models and the profile changed
    return result.outcome;
  }, kTasks);
}

void Backend::SetupCuda(app::CudaSetupRequest request) {
  if (!BeginTask(request.install ? Task::kCudaInstall : Task::kCudaCheck)) return;
  Run([this, request](client::Client& client) {
    const auto result = client.SetupCuda(request, TaskProgress());
    {
      std::lock_guard lock(mutex_);
      if (result.outcome.ok()) {
        snapshot_.cuda = result;
      } else {
        snapshot_.cuda.reset();  // the size is asked again
      }
    }
    if (request.install) Recheck();
    return result.outcome;
  }, kTasks);
}

void Backend::CheckHealth(bool detailed) {
  {
    std::lock_guard lock(mutex_);
    if (snapshot_.checking) return;
    snapshot_.checking = true;
  }
  Run(HealthCommand(detailed), kChecks);
}

void Backend::Recheck() {
  {
    std::lock_guard lock(mutex_);
    if (snapshot_.checking) {
      recheck_ = true;
      return;
    }
  }
  CheckHealth(false);
}

Backend::Command Backend::HealthCommand(bool detailed) {
  return [this, detailed](client::Client& client) {
    auto result = client.Health({detailed});
    std::lock_guard lock(mutex_);
    snapshot_.health = std::move(result);
    snapshot_.health_detailed = detailed;
    return app::Outcome{};  // an incomplete setup is a report, not an error
  };
}

// The channel's client, starting a server and checking its version when needed.
client::Client* Backend::Connect(Channel& channel, app::Outcome& outcome) {
  if (channel.client && !channel.client->broken()) return channel.client.get();
  auto process = std::make_unique<ServeProcess>();
  const bool started = process->Start(tinto_, channel.tree);
  {
    std::lock_guard lock(channel.mutex);
    channel.client.reset();
    channel.process = std::move(process);
    if (channel.closed) {
      channel.process->Kill();
      outcome = {app::ErrorKind::kFailed, "tinto is closing"};
      return nullptr;
    }
  }
  if (!started) {
    outcome = {app::ErrorKind::kFailed, "cannot start tinto.exe next to the tray"};
    return nullptr;
  }
  auto client = std::make_unique<client::Client>(*channel.process);
  outcome = client->Handshake(version_);
  if (!outcome.ok()) return nullptr;
  channel.client = std::move(client);
  return channel.client.get();
}

void Backend::Poll() {
  client::JobTracker tracker;
  client::AlertTracker alert_tracker;
  std::map<std::string, double> lengths;  // of finished recordings, read once
  std::unique_lock lock(mutex_);
  while (!quit_) {
    poll_now_ = false;
    const bool devices_wanted = std::exchange(want_devices_, false);
    const std::string viewed = viewed_;
    const bool trash_wanted = trash_wanted_ && watched_;
    std::size_t restored = 0;  // restores whose effect this poll will see
    for (const auto& restore : restores_) restored += restore.second ? 1 : 0;
    std::size_t answered = 0;  // stage commands whose effect this poll will see
    for (const auto& command : stages_) answered += command.second ? 1 : 0;
    lock.unlock();

    app::Outcome outcome;
    app::JobsResult jobs;
    client::Client* client = Connect(*poll_channel_, outcome);
    if (client) {
      jobs = client->Jobs();
      outcome = jobs.outcome;
    }
    app::DevicesResult devices;
    const bool devices_read = devices_wanted && client && outcome.ok();
    if (devices_read) devices = client->Devices();
    const auto now = std::chrono::steady_clock::now();
    const auto now_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();

    lock.lock();
    const auto pending = pending_;
    const auto started = started_job_;
    lock.unlock();

    client::JobView view;
    double seconds = 0.0;
    std::vector<JobEntry> entries;
    std::vector<app::Alert> alerts;
    app::RunsResult runs;
    std::filesystem::path transcript;
    app::TrashListResult trash;
    std::size_t read = 0;
    bool more = false;  // lengths left to read
    if (outcome.ok()) {
      if (!viewed.empty()) {
        runs = client->Runs(viewed);
        if (runs.outcome.ok()) {
          transcript = TranscriptOf(runs);
        } else {
          runs = {};  // the job is gone
        }
      }
      if (trash_wanted) trash = client->Trash();
      alerts = alert_tracker.Update(jobs.jobs, now_ms,
                                    static_cast<std::int64_t>(std::time(nullptr)));
      view = tracker.Update(jobs.jobs, pending, now_ms);
      if (!view.job_id.empty() && view.recording_id.empty()) {
        seconds = client->Status(view.job_id).committed_seconds;
      }
      for (auto job = jobs.jobs.rbegin(); job != jobs.jobs.rend(); ++job) {
        if (!job->valid) continue;
        JobEntry entry;
        if (job->id == view.job_id) {
          entry = {view, seconds};
        } else {
          entry.view = Settled(*job);
        }
        entry.audio_deleted = job->audio_deleted;
        const auto& record = job->stage(app::Stage::kRecord).state;
        if (entry.seconds <= 0.0 && (record == "complete" || record == "failed")) {
          if (const auto known = lengths.find(job->id); known != lengths.end()) {
            entry.seconds = known->second;
          } else if (read < kLengthsPerPoll) {
            ++read;  // a job that cannot be read is not asked again
            const auto status = client->Status(job->id);
            entry.seconds = lengths[job->id] =
                status.outcome.ok() ? status.committed_seconds : 0.0;
          } else {
            more = true;
          }
        }
        entries.push_back(std::move(entry));
      }
    }

    lock.lock();
    // A start is over once its job records, or has already ended.
    if (pending_ == client::Pending::kStart && !started.empty() && outcome.ok()) {
      bool over = view.recording_id == started;
      for (const auto& job : jobs.jobs) {
        const auto& record = job.stage(app::Stage::kRecord);
        if (job.id == started && !record.interrupted &&
            (record.state == "complete" || record.state == "failed")) {
          over = true;
        }
      }
      if (over || now - pending_since_ > kStartTimeout) {
        pending_ = client::Pending::kNone;
        started_job_.clear();
        poll_now_ = true;
      }
    }
    connection_error_ = outcome.ok() ? std::string() : outcome.message;
    if (outcome.ok()) {
      snapshot_.view = view;
      snapshot_.jobs = std::move(entries);
      if (devices_read && devices.outcome.ok()) snapshot_.devices = std::move(devices.inputs);
      snapshot_.recorded_seconds = seconds;
      snapshot_.ready = true;
      snapshot_.runs = std::move(runs);
      snapshot_.transcript = std::move(transcript);
    }
    // Not when the list stopped being wanted while it was read.
    if (trash_wanted && trash_wanted_ && outcome.ok()) {
      snapshot_.trash = std::move(trash);
      snapshot_.trash_read = true;
    }
    for (auto it = restores_.begin(); restored > 0 && it != restores_.end();) {
      if (it->second) {
        it = restores_.erase(it);
        --restored;
      } else {
        ++it;
      }
    }
    snapshot_.restoring.clear();
    for (const auto& restore : restores_) snapshot_.restoring.push_back(restore.first);
    // Commands are answered in order, so the first `answered` are the ones seen.
    for (auto it = stages_.begin(); answered > 0 && it != stages_.end();) {
      if (it->second) {
        it = stages_.erase(it);
        --answered;
      } else {
        ++it;
      }
    }
    snapshot_.pending.clear();
    for (const auto& command : stages_) snapshot_.pending.push_back(command.first);
    snapshot_.notice = notice_;
    alerts_.insert(alerts_.end(), std::make_move_iterator(alerts.begin()),
                   std::make_move_iterator(alerts.end()));
    snapshot_.error = command_error_.empty() ? connection_error_ : command_error_;
    lock.unlock();
    changed_();
    lock.lock();

    const std::chrono::milliseconds pause =
        more && watched_ ? kLengthsPause : std::chrono::seconds(watched_ ? 1 : 5);
    wake_.wait_for(lock, pause, [this] { return quit_ || poll_now_; });
  }
  lock.unlock();
  poll_channel_->client.reset();
  {
    std::lock_guard channel(poll_channel_->mutex);
    poll_channel_->process.reset();
  }
  lock.lock();
  --running_;
  wake_.notify_all();
}

void Backend::Act(LaneId id) {
  Lane& lane = *lanes_[id];
  std::unique_lock lock(mutex_);
  for (;;) {
    wake_.wait(lock, [&] { return quit_ || !lane.commands.empty(); });
    if (quit_) break;
    const Command command = std::move(lane.commands.front());
    lane.commands.pop_front();
    poll_now_ = true;  // show "Starting" or "Stopping" at once
    wake_.notify_all();
    lock.unlock();

    app::Outcome outcome;
    client::Client* client = Connect(lane.channel, outcome);
    if (client) outcome = command(*client);

    lock.lock();
    switch (id) {
      case kTasks:
        snapshot_.done_task = std::exchange(snapshot_.task, Task::kNone);
        snapshot_.task_error = outcome.ok() ? std::string() : outcome.message;
        break;
      case kChecks:
        snapshot_.checking = false;
        if (!client) {
          snapshot_.health = app::HealthResult{};
          snapshot_.health->outcome = outcome;
        }
        if (std::exchange(recheck_, false)) {
          snapshot_.checking = true;
          lane.commands.push_back(HealthCommand(false));
        }
        break;
      case kJobs:
      case kRecording:
        if (!client && id == kJobs) {  // the command never ran: no stage keeps waiting for it
          stages_.clear();
          snapshot_.pending.clear();
          restores_.clear();
          snapshot_.restoring.clear();
        }
        if (!outcome.ok()) {
          if (id == kRecording) pending_ = client::Pending::kNone;
          command_error_ = outcome.message;
          snapshot_.error = outcome.message;
        }
        break;
      case kLanes:
        break;
    }
    poll_now_ = true;
    wake_.notify_all();
    lock.unlock();
    changed_();
    lock.lock();
  }
  lock.unlock();
  lane.channel.client.reset();
  {
    std::lock_guard channel(lane.channel.mutex);
    lane.channel.process.reset();
  }
  lock.lock();
  --running_;
  wake_.notify_all();
}

}  // namespace tinto::tray

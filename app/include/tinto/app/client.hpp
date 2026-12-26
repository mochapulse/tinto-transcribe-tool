#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

#include "tinto/app/types.hpp"

// A client of `tinto serve` (docs/serve-protocol.md) for a user interface. It depends on no core
// library: the UI supplies the pipes through ITransport.
namespace tinto::client {

// Held by the running tray: one per Windows logon session.
inline constexpr const wchar_t* kTrayMutex = L"Local\\tinto-tray";

// One line-delimited channel to a `tinto serve` process.
class ITransport {
 public:
  virtual ~ITransport() = default;
  virtual bool WriteLine(const std::string& line) = 0;
  virtual bool ReadLine(std::string& line) = 0;  // false at end of stream
};

// Calls block until the server answers. A use case that fails and a broken channel both come back
// as a failed outcome; after the latter, broken() is true and the channel must be replaced.
class Client {
 public:
  explicit Client(ITransport& transport) : transport_(transport) {}

  // The version handshake: fails when the server was built from another version.
  app::Outcome Handshake(const std::string& version);
  app::JobsResult Jobs();
  app::StatusResult Status(const std::string& job_id);
  // Records into a new job with automatic processing.
  app::RecordResult Record();
  app::StopResult StopRecording(const std::string& job_id);
  app::RenameResult Rename(const std::string& job_id, const std::string& name);
  app::TrashResult Delete(const std::string& job_id);

  app::TrashListResult Trash();
  app::DevicesResult Devices();
  app::RunsResult Runs(const std::string& job_id);
  // The full setup (`calibrate_only` is not sent). It can download models and take minutes, and
  // the server answers nothing else meanwhile: give it a channel of its own. With `progress`,
  // each line the setup reports is handed over as it arrives, on the calling thread.
  using ProgressLine = std::function<void(const std::string& line)>;
  app::SetupResult Init(const app::SetupRequest& request, const ProgressLine& progress = {});

  bool broken() const { return broken_; }

 private:
  struct Call;
  ITransport& transport_;
  ProgressLine progress_;  // of the call in progress
  int next_id_ = 0;
  bool broken_ = false;
};

// True when `exe_dir` is install.ps1's default folder, <local app data>/Programs/tinto.
bool IsDefaultInstallDir(const std::filesystem::path& exe_dir,
                         const std::filesystem::path& local_app_data);

// The data folder, resolved as the CLI does: TINTO_HOME, else <user profile>/.tinto.
std::filesystem::path DataDir();
std::filesystem::path JobDir(const std::string& job_id);

}  // namespace tinto::client

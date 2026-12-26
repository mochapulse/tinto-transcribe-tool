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
//
// The server answers one request at a time. A call that can take minutes (Calibrate, Init,
// SetupCuda with `install`, Health with `detailed`) needs a channel of its own, or nothing else
// is answered meanwhile. With `progress`, each line the use case reports is handed over as it
// arrives, on the calling thread.
class Client {
 public:
  using ProgressLine = std::function<void(const std::string& line)>;

  explicit Client(ITransport& transport) : transport_(transport) {}

  // The version handshake: fails when the server was built from another version.
  app::Outcome Handshake(const std::string& version);
  app::JobsResult Jobs();
  app::StatusResult Status(const std::string& job_id);
  app::RenameResult Rename(const std::string& job_id, const std::string& name);

  // Records into a new job with automatic processing.
  app::RecordResult Record();
  // As asked: `source`, `device`, `process` (automatic processing), `job_id` and `name`.
  app::RecordResult Record(const app::RecordRequest& request);
  app::StopResult StopRecording(const std::string& job_id);

  // Any stage, with the options that apply to it (`model`, `lang`, `threads`, `speakers`,
  // `source`, `device`). The server refuses `foreground`.
  app::StageResult Start(const app::StageRequest& request);
  app::StageResult Resume(const app::StageRequest& request);
  app::StopResult Stop(const app::StopRequest& request);
  // Empty run IDs mean the latest runs.
  app::AlignResult Align(const app::AlignRequest& request);
  app::RunsResult Runs(const std::string& job_id);

  app::TrashResult Delete(const std::string& job_id,
                          app::DeleteTarget target = app::DeleteTarget::kJob);
  // Without `trash_id`, the newest matching deletion.
  app::TrashResult Restore(const app::RestoreRequest& request);
  app::TrashListResult Trash();

  app::DevicesResult Devices();
  // `detailed` is `tinto doctor`: it verifies the checksums. A finished report of an incomplete
  // setup has a failed outcome with an empty message, as App::Health does.
  app::HealthResult Health(const app::HealthRequest& request = {});
  // The full setup (`calibrate_only` is not sent). It can download models.
  app::SetupResult Init(const app::SetupRequest& request, const ProgressLine& progress = {});
  // `lazy`, `verify` and `clip`; `calibrate_only` and `skip_models` are not sent.
  app::SetupResult Calibrate(const app::SetupRequest& request, const ProgressLine& progress = {});
  // Without `install` it only reports. `expected_bytes` (0: not checked) refuses a download whose
  // size is no longer the one the user confirmed.
  app::CudaSetupResult SetupCuda(const app::CudaSetupRequest& request,
                                 const ProgressLine& progress = {});

  bool broken() const { return broken_; }

 private:
  struct Call;
  // Subscribes to progress when `progress` is set; it then holds for the calls that follow.
  app::Outcome Subscribe(const ProgressLine& progress);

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

#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "tinto/capture.hpp"
#include "tinto/app/alerts.hpp"
#include "tinto/app/types.hpp"
#include "tinto/daemon.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/transcriber.hpp"

// What an entrypoint injects into the application layer: the models that run the stages
// and the audio source that feeds the record stage. The shipped `tinto` injects the real
// ones (real_services.hpp); tests and the sandbox inject stand-ins.
namespace tinto::app {

// A transcription model after resolution.
struct ResolvedModel {
  std::string path;
  std::string id;
};

// Stage tuning an entrypoint may override (the real ones keep the stage defaults).
struct StageTuning {
  std::optional<std::uint64_t> transcribe_window_frames;
  std::optional<std::chrono::milliseconds> transcribe_poll_interval;
  std::optional<std::uint64_t> diarize_chunk_frames;
};

class IModelFactory {
 public:
  virtual ~IModelFactory() = default;

  // `configured` is the --model flag or the profile's pick (empty: none). On failure sets
  // `error` (without a command prefix).
  virtual bool ResolveTranscriptionModel(const std::string& configured, ResolvedModel& out,
                                         std::string& error) = 0;
  // nullptr when this build has no transcription backend. `threads` <= 0: automatic.
  virtual std::unique_ptr<ITranscriber> MakeTranscriber(const ResolvedModel& model,
                                                        const std::string& lang, int threads) = 0;

  // Identifier recorded in the job for the diarization model; `configured` is the profile's
  // pick (empty: none).
  virtual std::string DiarizationModelId(const std::string& configured) = 0;
  // Checks the diarization models exist. On failure sets `error`.
  virtual bool CheckDiarizationModels(std::string& error) = 0;
  // nullptr when this build has no diarization backend.
  virtual std::unique_ptr<IDiarizer> MakeDiarizer(int threads, int speakers) = 0;

  virtual StageTuning Tuning() const { return {}; }
};

// What the record stage needs to run in this process.
struct RecordRun {
  std::string job_id;
  Source source = Source::kDefault;
  std::string device;
  bool foreground = false;
  WorkerControl* worker = nullptr;  // acquired; the backend publishes it when ready
  std::function<void()> ready;      // called once after publishing a readable audio.wav
};

// The audio source of the record stage: capture, VAD gate and the job's audio.wav.
class IRecordBackend {
 public:
  virtual ~IRecordBackend() = default;
  // Checks what recording needs (models, devices) before a job is created. On failure sets
  // `error` (without a command prefix).
  virtual bool Check(std::string& error) = 0;
  // Records into the job until `run.worker->StopRequested()`. Returns false on failure,
  // with `error` set when the backend has something to report.
  virtual bool Run(const RecordRun& run, std::string& error) = 0;
};

struct Services {
  // Capability only: this does not report the device used by a transcription.
  std::function<CudaCapability()> cuda_probe;
  std::shared_ptr<IModelFactory> models;
  std::shared_ptr<IRecordBackend> recorder;
  // Names of the selectable input devices; empty function: none are listed.
  std::function<std::vector<std::string>()> list_inputs;
  // Executable that runs detached stage workers. Empty: the `tinto` executable next to
  // the running one (never a UI executable). Only tests and the sandbox override it.
  std::filesystem::path worker_executable;
  // Starts the desktop companion once a recording is accepted; empty when the platform has
  // none. It must not print, block for long or affect the recording.
  std::function<void()> start_companion;
  // Tells the user that a job completed or a stage failed; empty when this process has nothing
  // to send it with. It must be bounded in time and must not throw for a missing service.
  std::function<void(const Alert&)> notify;
};

// Sends `alert` to the desktop's notification server (org.freedesktop.Notifications), waiting at
// most `timeout`. Linux only. On failure sets `error` and returns false.
bool SendDesktopNotification(const Alert& alert, std::chrono::milliseconds timeout,
                             std::string& error);

// Starts `tinto-tray.exe` next to the running executable unless one already runs in this
// session. Does nothing when there is none, and elsewhere than Windows.
void LaunchCompanion();

// Capture implementation a real record backend opens; defaults to the shared miniaudio one.
using CaptureFactory = std::function<std::unique_ptr<ICapture>()>;

}  // namespace tinto::app

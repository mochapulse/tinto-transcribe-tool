#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "tinto/app/live_signal.hpp"
#include "tinto/audio_mixer.hpp"
#include "tinto/config.hpp"
#include "tinto/gate.hpp"
#include "tinto/job_recorder.hpp"
#include "tinto/transcriber.hpp"

namespace tinto {

class Pipeline {
 public:
  struct ModelPaths {
    std::string vad_model;
  };

  Pipeline(Config cfg, ModelPaths paths);
  ~Pipeline();

  Pipeline(const Pipeline&) = delete;
  Pipeline& operator=(const Pipeline&) = delete;

  // Record into an existing job (see job_store.hpp): speech that passes the VAD
  // gate goes to <job>/audio.wav with timemap.json and the committed-frames
  // watermark. Needs a gate (whisper build and VAD model). Call before Start().
  void SetJobId(std::string job_id) { job_id_ = std::move(job_id); }

  // Audio source to record from (microphone, loopback, a file replay). Without one,
  // Start() opens the shared miniaudio capture. Call before Start().
  void SetCapture(std::unique_ptr<ICapture> capture) { capture_ = std::move(capture); }

  // Speech gate to use instead of the whisper VAD gate. Call before Start().
  void SetGate(std::unique_ptr<IGate> gate) { gate_ = std::move(gate); }

  // Where to publish the live signal. Without one, Start() creates the job's shared mapping and
  // records without it when that fails. Call before Start().
  void SetSignal(std::unique_ptr<live::Writer> signal) { signal_ = std::move(signal); }

  // Fix capture-timeline second 0 and its wall-clock time instead of reading the clocks, so a
  // replay gives the same files every time. Call before Start().
  void SetSessionStart(AudioMixer::Clock::time_point epoch, std::int64_t wall_ms) {
    session_start_ = std::make_pair(epoch, wall_ms);
  }

  bool Start();
  void Run(const CancelTranscription& stop_requested,
           const CancelTranscription& cancel_requested);

 private:
  bool StartImpl();
  void Finish(const CancelTranscription& should_cancel);
  void ProcessBuffer(bool final);

  Config cfg_;
  ModelPaths model_paths_;

  std::unique_ptr<ICapture> capture_;
  std::unique_ptr<IGate> gate_;
  std::unique_ptr<live::Writer> signal_;  // written by the capture callbacks
  std::optional<std::pair<AudioMixer::Clock::time_point, std::int64_t>> session_start_;

  AudioMixer mixer_;
  std::atomic<bool> accept_audio_{false};

  std::string job_id_;
  std::unique_ptr<JobRecorder> recorder_;
  std::string job_error_;
  bool run_completed_ = false;  // Run() reached its normal end (stop requested)
  bool started_ = false;
  bool finished_ = false;
};

}  // namespace tinto

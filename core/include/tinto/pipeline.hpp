#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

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

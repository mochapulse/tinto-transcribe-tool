#include "tinto/pipeline.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <optional>
#include <thread>
#include <utility>

#include "tinto/capture_factory.hpp"
#include "tinto/paths.hpp"

#ifdef TINTO_WITH_WHISPER
#include "tinto/gate_factory.hpp"
#endif

namespace tinto {

Pipeline::Pipeline(Config cfg, ModelPaths paths)
    : cfg_(std::move(cfg)), model_paths_(std::move(paths)) {}

Pipeline::~Pipeline() { Finish([] { return true; }); }

bool Pipeline::Start() {
  if (StartImpl()) return true;
  // A failed start must not leave the record stage running or pending.
  if (recorder_) recorder_->Close(JobState::kFailed, "recording failed to start");
  recorder_.reset();
  return false;
}

bool Pipeline::StartImpl() {
  if (job_id_.empty()) {
    std::cerr << "pipeline: recording needs a job (SetJobId)\n";
    return false;
  }

  if (!capture_) capture_ = MakeCapture();
  if (!capture_) {
    std::cerr << "pipeline: failed to create capture device\n";
    return false;
  }

  // A job records speech only (D1), so it always needs the gate.
  if (!gate_) {
#ifdef TINTO_WITH_WHISPER
  if (model_paths_.vad_model.empty() || !std::filesystem::exists(model_paths_.vad_model)) {
    std::cerr << "pipeline: VAD model not found: " << model_paths_.vad_model
              << "\n  hint: download models into " << paths::models_dir().string()
              << "/\n";
    return false;
  }
  gate_ = MakeWhisperVadGate(model_paths_.vad_model);
#else
  std::cerr << "pipeline: built without whisper — the speech gate is unavailable\n";
  return false;
#endif
  }

  const auto epoch = session_start_ ? session_start_->first : AudioMixer::Clock::now();
  mixer_.Reset(epoch);
  const auto wall_ms = session_start_ ? session_start_->second
                                      : std::chrono::duration_cast<std::chrono::milliseconds>(
                                            std::chrono::system_clock::now().time_since_epoch())
                                            .count();
  recorder_ = std::make_unique<JobRecorder>(job_id_, static_cast<std::int64_t>(wall_ms));
  if (!recorder_->Open()) {
    std::cerr << "pipeline: " << recorder_->error() << "\n";
    recorder_.reset();
    return false;
  }
  accept_audio_.store(true, std::memory_order_relaxed);
  if (!signal_) signal_ = live::Writer::Create(job_id_);
  auto cb = [this](const AudioFrame& frame) {
    if (!accept_audio_.load(std::memory_order_relaxed)) return;
    // Before the mixer and the gate, so that a viewer also sees silence.
    if (signal_) {
      signal_->Write(frame.source == AudioSource::kInput ? live::Source::kMicrophone
                                                         : live::Source::kSystem,
                     frame.samples, frame.count);
    }
    mixer_.Push(frame);
  };
  if (!capture_->Start(cfg_.source, cfg_.device, std::move(cb))) {
    std::cerr << "pipeline: failed to start requested capture sources"
              << (cfg_.device.empty() ? "" : " (device: " + cfg_.device + ")")
              << "\n";
    return false;
  }

  started_ = true;
  std::cout << "pipeline: started lang=" << cfg_.lang << " job=" << job_id_ << "\n";
  return true;
}

void Pipeline::Run(const CancelTranscription& stop_requested,
                   const CancelTranscription& cancel_requested) {
  constexpr auto kPollInterval = std::chrono::milliseconds(200);
  // Leave headroom below the Windows stop client's wait timeout.
  constexpr auto kShutdownBudget = std::chrono::seconds(25);
  std::optional<AudioMixer::Clock::time_point> deadline;
  const CancelTranscription should_cancel = [&] {
    if (!deadline && stop_requested()) {
      accept_audio_.store(false, std::memory_order_relaxed);
      deadline = AudioMixer::Clock::now() + kShutdownBudget;
    }
    return cancel_requested() || (deadline && AudioMixer::Clock::now() >= *deadline);
  };

  while (!stop_requested()) {
    capture_->Refresh();
    ProcessBuffer(false);
    if (stop_requested()) break;
    std::this_thread::sleep_for(kPollInterval);
  }
  should_cancel();  // Start the deadline even when we stopped between batches.
  run_completed_ = true;
  std::cout << "record: finalizing captured audio" << std::endl;
  Finish(should_cancel);
}

void Pipeline::Finish(const CancelTranscription&) {
  if (finished_) return;
  finished_ = true;

  accept_audio_.store(false, std::memory_order_relaxed);
  if (capture_) {
    capture_->Stop();
    capture_.reset();
  }
  signal_.reset();  // No callback runs after Stop().

  if (!started_) return;
  ProcessBuffer(true);

  if (recorder_) {
    const JobState final_state = !job_error_.empty() ? JobState::kFailed
                                 : run_completed_    ? JobState::kComplete
                                                     : JobState::kPaused;
    recorder_->Close(final_state, job_error_);
    std::cout << "pipeline: job " << job_id_ << " record stage "
              << ToString(final_state) << "\n";
    recorder_.reset();
  }

  gate_.reset();
}

void Pipeline::ProcessBuffer(bool final) {
  const auto audio = mixer_.Drain(AudioMixer::Clock::now(), final);
  if (!gate_ || (!final && audio.empty())) return;
  if (!audio.empty()) gate_->Feed(audio.data(), audio.size());
  const auto segments = gate_->Drain(final);

  if (recorder_ && job_error_.empty()) {
    for (const auto& seg : segments) {
      if (!recorder_->AddSegment(seg)) {
        job_error_ = recorder_->error();
        break;
      }
    }
    if (job_error_.empty() && !recorder_->Tick(std::chrono::steady_clock::now())) {
      job_error_ = recorder_->error();
    }
    if (!job_error_.empty()) std::cerr << "pipeline: " << job_error_ << "\n";
  }
}

}  // namespace tinto

#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

#include "tinto/job.hpp"
#include "tinto/transcriber.hpp"

// The transcribe stage of a staged job. It depends only on <job>/audio.wav and
// the record watermark in job.json: it reads the WAV in fixed windows, never
// past the committed-frames watermark, and finishes only when the record stage
// is `complete` and every frame was consumed. After each window it commits a
// checkpoint (frames consumed) in job.json together with the partial transcript,
// so a stopped or crashed run resumes with no duplicates and no gaps.
//
// Output lives in <job>/transcribe/<run-id>/ (run.json, segments.json,
// transcript.md); runs are never overwritten and <job>/transcribe/latest names
// the newest run.
namespace tinto {

inline constexpr std::uint64_t kTranscribeWindowFrames = 30 * 16000;  // ~30 s

struct TranscribeOptions {
  std::string job_id;
  std::string model_id;  // recorded in run.json and job.json
  std::string settings;  // opaque (JSON text) settings, recorded in run.json
  std::uint64_t window_frames = kTranscribeWindowFrames;
  // How long to wait for the recorder to publish more audio.
  std::chrono::milliseconds poll_interval{500};
  std::function<bool()> cancel;               // optional; true stops the stage (paused)
  std::function<void(double)> on_progress;    // optional; called with percent 0..100
};

struct TranscribeResult {
  // kComplete, kPaused (cancelled, or the record stage paused) or kFailed.
  JobState state = JobState::kFailed;
  std::string error;  // set when failed
  std::string run_id;
  double percent = 0.0;
  std::uint64_t frames_done = 0;
  std::string backend;  // primary backend of the last committed window
};

// Run (or resume) the transcribe stage of one job to completion, cancellation or
// failure. Takes the transcribe StageLock; a corrupt audio.wav fails the stage
// with a clear error and no retry.
TranscribeResult RunTranscribeStage(ITranscriber& transcriber, const TranscribeOptions& options);

// Progress against the known total when the record stage is complete, else
// against the watermark (capped below 100 because more audio may arrive).
// Never decreases below `previous`; reaches 100 only when `record_complete` and
// `done_frames >= total_frames`.
double TranscribePercent(std::uint64_t done_frames, std::uint64_t total_frames,
                         bool record_complete, double previous);

// Lowercase hex SHA-256 of the first `bytes` bytes of a file; empty string when
// the file cannot be read or is shorter than `bytes`.
std::string Sha256Prefix(const std::filesystem::path& file, std::uint64_t bytes);

}  // namespace tinto

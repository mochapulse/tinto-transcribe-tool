#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "tinto/diarization.hpp"
#include "tinto/job.hpp"

// The diarize stage of a staged job. It depends only on <job>/audio.wav (it never
// waits for the transcript), takes the diarize StageLock, validates the WAV like
// D13, checkpoints into job.json and writes an immutable versioned run to
// <job>/diarize/<run-id>/ (meta.json, turns.json) with a `latest` pointer file.
// Merging turns into a transcript is a separate cheap step: see align.hpp.
namespace tinto {

// A speaker-diarization backend. Turn times are seconds on the audio.wav clock.
class IDiarizer {
 public:
  virtual ~IDiarizer() = default;

  // Identifier recorded in job.json and the run metadata.
  virtual std::string ModelId() const = 0;
  // Settings as JSON text, recorded in the run metadata (default: none).
  virtual std::string Settings() const { return "{}"; }

  // Whole-audio analysis. `progress` takes 0..100 and returns false to cancel;
  // return nullopt when cancelled. Throw std::runtime_error on failure.
  virtual std::optional<std::vector<SpeakerTurn>> Diarize(
      const std::vector<float>& samples,
      const std::function<bool(double)>& progress) = 0;

  // A backend that can resume advertises it and implements Process: analyse the
  // frames [from, to) of `samples`, carrying opaque `state` (stored in the
  // checkpoint) between calls. Such a backend may also run on a recording that
  // is still growing.
  virtual bool SupportsIncremental() const { return false; }
  virtual std::vector<SpeakerTurn> Process(const std::vector<float>& samples,
                                           std::uint64_t from, std::uint64_t to,
                                           std::string& state);
};

struct DiarizeOptions {
  std::function<bool()> cancel;               // return true to stop (-> paused)
  std::uint64_t chunk_frames = 16000 * 60;    // incremental step size
  bool pending_only = false;                 // automatic run after capture and transcription
};

struct DiarizeResult {
  bool ok = false;                 // run completed and was published
  JobState state = JobState::kPending;  // diarize stage state afterwards
  std::string error;
  std::string run_id;              // run produced or resumed (empty if none)
  std::vector<SpeakerTurn> turns;
};

// Run (or resume) the diarize stage of `job_id`. Outcomes:
//   completed          -> ok, stage complete, run published, `latest` updated
//   cancelled          -> not ok, stage paused, checkpoint kept (resumable)
//   corrupt audio.wav  -> not ok, stage failed with a clear error (no retry)
//   locked/missing job, or record not finished for a non-incremental backend
//                      -> not ok, stage state untouched
DiarizeResult RunDiarizeStage(const std::string& job_id, IDiarizer& diarizer,
                              const DiarizeOptions& options = {});

// Validate <job>/audio.wav against `job` (D13): RIFF/WAVE header, mono f32 at
// 16 kHz, data length vs file size and the committed watermark, and the whole
// length once the record stage is complete. `sha256` is filled when the record is
// complete. Returns an empty string when valid, otherwise the error message.
std::string ValidateJobAudio(const std::string& job_id, const Job& job,
                             std::uint64_t* frames = nullptr, std::string* sha256 = nullptr);

// Paths and run discovery.
std::filesystem::path DiarizeDir(const std::string& job_id);
std::optional<std::string> LatestDiarizeRun(const std::string& job_id);

// turns.json round trip.
std::string TurnsToJson(const std::vector<SpeakerTurn>& turns);
std::optional<std::vector<SpeakerTurn>> TurnsFromJson(const std::string& text);
std::optional<std::vector<SpeakerTurn>> LoadRunTurns(const std::string& job_id,
                                                     const std::string& run_id);

// SHA-256 as 64 lowercase hex characters.
std::string Sha256Hex(const std::string& data);

// Sherpa-onnx backed diarizer wrapping AnalyzeSpeakers; nullptr in a build
// without TINTO_WITH_DIARIZATION. `models` holds segmentation.int8.onnx and
// embedding.onnx; speaker_count 0 counts automatically.
std::unique_ptr<IDiarizer> MakeSherpaDiarizer(const std::filesystem::path& models,
                                              int threads, int speaker_count);

}  // namespace tinto

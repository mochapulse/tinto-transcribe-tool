#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

// Staged job model: one job = one recording processed by independent stages
// (record, transcribe, diarize), each with its own state machine. The on-disk
// form is job.json (see job_store.hpp); this header is pure and I/O free.
namespace tinto {

enum class Stage { kRecord, kTranscribe, kDiarize };
enum class JobState { kPending, kRunning, kPaused, kComplete, kFailed };

inline constexpr std::array<Stage, 3> kAllStages = {
    Stage::kRecord, Stage::kTranscribe, Stage::kDiarize};
inline constexpr std::array<JobState, 5> kAllJobStates = {
    JobState::kPending, JobState::kRunning, JobState::kPaused,
    JobState::kComplete, JobState::kFailed};

// Current on-disk format version written into job.json.
inline constexpr int kJobFormatVersion = 1;

// Longest job name, in Unicode code points.
inline constexpr std::size_t kMaxJobNameLength = 120;

// Why `name` cannot be a job name, or an empty string when it can. A name is valid UTF-8 of
// at most kMaxJobNameLength code points, not blank and without control characters. It is
// display text only, never a path or an identifier.
std::string JobNameError(const std::string& name);

const char* ToString(Stage stage);
const char* ToString(JobState state);
std::optional<Stage> ParseStage(const std::string& name);
std::optional<JobState> ParseJobState(const std::string& name);

// Valid transitions:
//   pending  -> running
//   running  -> paused | complete | failed
//   paused   -> running | failed
//   failed   -> running   (retry/resume)
//   complete -> (terminal)
// A transition to the same state is rejected.
bool CanTransition(JobState from, JobState to);

struct StageStatus {
  JobState state = JobState::kPending;
  double percent = 0.0;       // 0..100
  std::string checkpoint;     // opaque, stage-specific resume marker
  std::string error;          // last failure message; empty when none
  std::string backend;        // transcribe: primary backend of the last committed window
};

struct Job {
  int version = kJobFormatVersion;
  std::string tinto_version;         // tinto version that created the job; informational only (format "version" decides validity)
  std::string id;
  std::string created;               // ISO-8601 UTC, e.g. 2026-12-18T17:58:00Z
  std::string config_snapshot;       // opaque (JSON text) config at creation
  std::uint64_t committed_frames = 0;  // record's committed-frames watermark
  std::string transcription_model;   // may be empty
  std::string diarization_model;     // may be empty
  std::string name;                  // optional display name; empty means unnamed
  bool audio_deleted = false;        // audio.wav was moved to the trash
  StageStatus record;
  StageStatus transcribe;
  StageStatus diarize;

  StageStatus& stage(Stage s);
  const StageStatus& stage(Stage s) const;
};

// Apply a state transition to one stage. Returns false (and leaves the job
// unchanged) when the transition is not allowed. Entering `running` or
// `complete` clears the error; `complete` sets percent to 100; `failed` stores
// `error`.
bool TransitionStage(Job& job, Stage s, JobState to, const std::string& error = "");

// JSON round trip. FromJson returns nullopt on malformed or invalid input
// (bad JSON, missing fields, unknown state, unsupported version, bad percent).
std::string ToJson(const Job& job);
std::optional<Job> FromJson(const std::string& text);

}  // namespace tinto

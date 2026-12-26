#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Plain data shared by the application layer (app/): requests in, results out. Nothing
// here knows about argv, terminals or JSON; json.hpp serializes every struct.
namespace tinto::app {

enum class Stage { kRecord, kTranscribe, kDiarize };
inline constexpr std::array<Stage, 3> kAllStages = {Stage::kRecord, Stage::kTranscribe,
                                                    Stage::kDiarize};
const char* ToString(Stage stage);
std::optional<Stage> ParseStage(const std::string& name);

// Where a recording captures from.
enum class Source { kDefault, kInput, kSystem, kBoth };
const char* ToString(Source source);
// Accepts "input", "system" or "both".
std::optional<Source> ParseSource(const std::string& name);
// The reason a source/device pair is invalid, or an empty string.
std::string RecordOptionsError(Source source, const std::string& device);

// How a use case ended. `message` is the complete human-readable text, command prefix
// included (for example "start: transcribe of job X is already running (PID 7)").
enum class ErrorKind {
  kNone,
  kUsage,   // the request itself is invalid (bad combination of options)
  kFailed,  // the operation failed (unknown job, wrong state, runtime error)
};

struct Outcome {
  ErrorKind kind = ErrorKind::kNone;
  std::string message;
  bool ok() const { return kind == ErrorKind::kNone; }
};

Outcome Usage(std::string message);
Outcome Failure(std::string message);

// Version of tinto (the VERSION file).
const char* Version();

// ---- jobs / status --------------------------------------------------------------

struct StageView {
  std::string state = "pending";  // pending, running, paused, complete or failed
  double percent = 0.0;
  std::string error;
  bool interrupted = false;  // job.json says running but the worker process is gone
  std::int32_t pid = 0;      // live worker, else 0
  std::string model;         // model the stage ran with; empty when none
  std::string backend;       // transcribe: primary backend of the last committed window
};

struct JobSummary {
  std::string id;
  std::string created;
  bool valid = true;  // false when job.json cannot be read
  std::string name;   // optional display name; empty means unnamed
  bool audio_deleted = false;  // the recording is in the trash (or purged): not playable
  bool auto_process = false;   // transcription and diarization run on their own
  std::array<StageView, 3> stages;
  std::string created_local;  // Human presentation; JSON keeps the stored UTC instant.
  const StageView& stage(Stage s) const { return stages[static_cast<std::size_t>(s)]; }
  StageView& stage(Stage s) { return stages[static_cast<std::size_t>(s)]; }
};

struct JobsResult {
  Outcome outcome;
  std::vector<JobSummary> jobs;
};

struct StatusRequest {
  std::string job_id;
};

struct StatusResult {
  Outcome outcome;
  JobSummary job;
  std::uint64_t committed_frames = 0;
  double committed_seconds = 0.0;
};

// Sets or changes a job's display name. Nothing else of the job changes.
struct RenameRequest {
  std::string job_id;
  std::string name;  // UTF-8, at most 120 code points, not blank, no control characters
};

struct RenameResult {
  Outcome outcome;
  std::string job_id;  // set on success
  std::string name;    // set on success
};

// ---- delete / restore ---------------------------------------------------------------

// What a deletion moves to the trash: the whole job, or only its transcripts or its audio.
enum class DeleteTarget { kJob, kTranscript, kAudio };
const char* ToString(DeleteTarget target);
// Accepts "transcript" or "audio"; the whole job is the absence of a target.
std::optional<DeleteTarget> ParseDeleteTarget(const std::string& name);

struct DeleteRequest {
  std::string job_id;
  DeleteTarget target = DeleteTarget::kJob;
};

struct RestoreRequest {
  std::string job_id;
  std::optional<DeleteTarget> target;  // empty restores the newest deletion of the job
  // A TrashEntry::trash_id: only that entry, which must match `job_id` and any `target`.
  std::optional<std::string> trash_id;
};

// delete and restore share one result.
struct TrashResult {
  Outcome outcome;
  std::string job_id;                         // set on success
  DeleteTarget target = DeleteTarget::kJob;   // what was moved
  std::string trash_id;  // entry under trash/; empty when only stage state had to be cleared
};

// What is in the trash. `restore` brings back by job and target, the newest deletion first, or
// the entry named by RestoreRequest::trash_id.
struct TrashEntry {
  std::string trash_id;                      // entry under trash/
  std::string job_id;
  DeleteTarget target = DeleteTarget::kJob;  // what was moved
  std::string name;                          // the job's display name; empty means unnamed
  std::string deleted_at;                    // UTC, ISO 8601
  int days_left = 0;                         // before the entry is purged, rounded up
};

struct TrashListResult {
  Outcome outcome;
  std::vector<TrashEntry> entries;  // newest first
};

// ---- runs / input devices ---------------------------------------------------------------

struct RunsRequest {
  std::string job_id;
};

// One transcription or diarization run of a job.
struct RunInfo {
  std::string run_id;
  std::string model;
  std::string state;     // transcribe: as recorded by the run; diarize: complete or incomplete
  std::string started;   // UTC; empty when not recorded
  std::string finished;  // UTC; empty while unfinished
  bool latest = false;   // the run `align` uses by default
  int speakers = 0;      // diarize: speakers found
  // transcribe: transcript.md; diarize: aligned.md, once aligned. Empty when there is none.
  std::string path;
};

struct RunsResult {
  Outcome outcome;
  std::string job_id;               // set on success
  std::vector<RunInfo> transcribe;  // oldest first
  std::vector<RunInfo> diarize;     // oldest first
};

struct DevicesResult {
  Outcome outcome;
  std::vector<std::string> inputs;  // names `record` accepts as `device`
};

// ---- record / stages --------------------------------------------------------------

enum class LaunchState { kNone, kStarted, kStarting };

struct RecordRequest {
  Source source = Source::kDefault;
  std::string device;
  bool foreground = false;   // record in this process instead of a detached worker
  std::string job_id;        // an existing pending job to record into; empty creates one
  bool process = false;      // start transcription with capture, then diarize
  std::optional<std::string> name;  // display name; same rules as RenameRequest::name
};

struct RecordResult {
  Outcome outcome;
  std::string job_id;
  LaunchState launch = LaunchState::kNone;  // set when a detached worker was launched
  std::int32_t worker_pid = 0;
  std::string log_path;
  bool recorded = false;  // the recording ran in this process and has ended
};

// start and resume share one request.
struct StageRequest {
  std::string job_id;
  Stage stage = Stage::kTranscribe;
  bool foreground = false;
  std::optional<std::string> model;  // transcribe
  std::optional<std::string> lang;   // transcribe
  std::optional<int> threads;        // transcribe, diarize
  std::optional<int> speakers;       // diarize
  std::optional<std::string> source; // record: input, system or both
  std::optional<std::string> device; // record
  bool pending_only = false;       // automatic diarization must never restart an existing run
};

struct StageResult {
  Outcome outcome;
  LaunchState launch = LaunchState::kNone;
  std::int32_t worker_pid = 0;
  std::string log_path;
  // Set when the stage ran in this process (a worker or --foreground).
  bool ran = false;
  std::string state;   // state after the run
  std::string run_id;  // run produced or resumed
  std::string backend; // transcribe: primary backend of the last committed window
  double percent = 0.0;
  bool recorded = false;  // record stage: the recording ended
  std::string job_id;
};

struct StopRequest {
  std::string job_id;
  Stage stage = Stage::kTranscribe;
};

struct StopResult {
  Outcome outcome;
  std::string state;  // stage state after the stop
};

struct AlignRequest {
  std::string job_id;
  std::string transcribe_run;
  std::string diarize_run;
};

struct AlignResult {
  Outcome outcome;
  std::string job_id;
  std::string run_id;
  std::string aligned_path;
  std::uint64_t speakers = 0;
  std::uint64_t labeled_segments = 0;
  bool changed = false;
};

// ---- init / calibrate / health ----------------------------------------------------------

struct ProfileInfo {
  std::string path;
  std::string os;
  std::string distro;
  std::string cpu;
  int cores_physical = 0;
  int threads_logical = 0;
  int ram_gb = 0;
  int vram_mb = 0;
  bool avx2 = false;
  std::string gpu;
  std::string accel;
  std::string transcription_model;
  std::string diarization_model;
  std::string decision_source;
  int threads_batch = 1;
  std::string lang;
  std::string backend;
};

struct SetupRequest {
  bool calibrate_only = false;  // `tinto calibrate`; false is `tinto init`
  bool skip_models = false;     // init only
  bool lazy = false;
  bool verify = false;
  std::string clip;  // local calibration clip instead of the table's
};

struct CudaCapability {
  bool available = false;
  std::string reason = "CUDA capability has not been checked";
};

struct SetupResult {
  Outcome outcome;
  ProfileInfo profile;
  CudaCapability cuda;
  std::vector<std::string> warnings;
};

struct CudaSetupRequest {
  bool install = false;
  std::uint64_t expected_bytes = 0;
};

struct CudaSetupResult {
  Outcome outcome;
  CudaCapability backend;
  bool installed = false;
  bool compatible = false;
  std::string compatibility;
  std::uint64_t download_bytes = 0;
};

struct AssetStatus {
  std::string name;
  std::string label;
  bool shown = true;  // listed in the short form of the report
};

struct AudioProbe {
  bool enumerated = false;
  std::string backend;
  unsigned inputs = 0;
  unsigned outputs = 0;
};

struct HealthRequest {
  bool detailed = false;  // `tinto doctor`: verify file hashes and list everything
};

struct HealthResult {
  CudaCapability cuda;
  Outcome outcome;  // failed with the error text when the report could not be built
  bool ready = false;
  std::string version;
  std::string data_dir;
  std::string profile_path;
  bool has_profile = false;
  std::string os;
  std::string distro;
  int cores_physical = 0;
  int ram_gb = 0;
  bool downloader_available = false;
  bool transcription_built_in = false;
  bool diarization_built_in = false;
  std::vector<AssetStatus> assets;
  std::size_t models_total = 0;
  std::size_t models_ready = 0;
  std::size_t models_pending = 0;
  AudioProbe audio;
  bool worker_running = false;
};

}  // namespace tinto::app

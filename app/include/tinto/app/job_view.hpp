#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "tinto/app/types.hpp"

// What the tray shows, derived from the job list: which job, its phase and what may be done.
// Plain logic with no drawing and no clock of its own.
namespace tinto::client {

enum class Phase {
  kNoJobs,        // nothing recorded yet
  kReady,         // nothing is running
  kStarting,      // a recording was requested and its worker is not up yet
  kRecording,
  kStopping,
  kTranscribing,
  kDiarizing,
  kPaused,        // the newest job has a paused stage
  kFailed,        // the newest job has a failed stage
};
const char* ToString(Phase phase);

// What the tray itself asked for and has no answer to yet.
enum class Pending { kNone, kStart, kStop };

struct StageBar {
  double fraction = 0.0;  // 0..1
  bool running = false;
  bool failed = false;
  bool paused = false;
  bool complete = false;
};

struct JobView {
  Phase phase = Phase::kNoJobs;
  std::string job_id;  // the shown job; empty when there is none
  std::string name;
  std::string created;
  std::string recording_id;  // the job capturing now, else empty
  std::array<StageBar, 3> stages;
  std::string problem;  // error text of a failed stage
  bool busy = false;    // a stage of the shown job runs: it cannot be deleted
};

// A recording that starts is briefly reported as interrupted (its worker has not published
// itself yet); it is shown as starting until that lasts longer than this.
inline constexpr std::int64_t kInterruptedGraceMs = 5000;

// The next automatic stage is shown as under way only this long while its worker has not
// started: a pending stage can also mean a deleted transcript or a worker that never came.
inline constexpr std::int64_t kHandoffGraceMs = 30000;

// Picks the recording job, else the newest job with a running stage, else the newest job.
// `jobs` is oldest first, as `tinto jobs` returns it.
class JobTracker {
 public:
  JobView Update(const std::vector<app::JobSummary>& jobs, Pending pending, std::int64_t now_ms);

 private:
  std::string interrupted_id_;
  std::int64_t interrupted_since_ms_ = 0;
  std::string handoff_;  // job and pending stage being waited for
  std::int64_t handoff_since_ms_ = 0;
};

// Seconds since the Unix epoch of a stored "YYYY-MM-DDTHH:MM:SS[.mmm]Z" instant.
std::optional<std::int64_t> ParseUtcSeconds(const std::string& text);
std::string FormatClock(std::int64_t seconds);  // "HH:MM:SS"; negative is zero

// Waveform columns: the smallest and largest sample of each `bucket`-sample column, the newest at
// the right. `samples` ends at running sample number `end`; columns are aligned to multiples of
// `bucket`, so a column does not change shape while it scrolls. Columns without data are zero.
struct Column {
  float low = 0.0f;
  float high = 0.0f;
};
void WaveColumns(const float* samples, std::size_t count, std::uint64_t end, std::size_t bucket,
                 Column* columns, std::size_t n);

}  // namespace tinto::client

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "tinto/job.hpp"

// On-disk job store under <TINTO_HOME or ~/.tinto>/jobs/<id>/: atomic job.json
// writes, unique job IDs, and a cross-process advisory lock per stage.
namespace tinto::jobs {

std::filesystem::path JobsDir();                          // <home>/jobs
std::filesystem::path JobDir(const std::string& id);      // <home>/jobs/<id>
std::filesystem::path JobFile(const std::string& id);     // <home>/jobs/<id>/job.json

// Atomically reserve a directory named after its actual local creation time.
struct Reservation {
  std::string id;
  std::int64_t utc_ms;
};
std::optional<Reservation> ReserveTimestampDirectory(
    const std::filesystem::path& parent, const std::function<std::int64_t()>& now);
std::optional<Reservation> ReserveTimestampDirectory(const std::filesystem::path& parent);

// Write `content` to `path` atomically: write and flush `TempPathFor(path)`,
// then rename over `path`. On any failure returns false and leaves the previous
// `path` untouched. A leftover temp file from a crashed writer is overwritten.
bool WriteFileAtomic(const std::filesystem::path& path, const std::string& content);
std::filesystem::path TempPathFor(const std::filesystem::path& path);  // path + ".tmp"

// Create a new job directory with a fresh unique ID, fill job.id and
// job.created (ISO-8601 UTC) and write the initial job.json. Returns false on
// failure.
bool CreateJob(Job& job);

// Persist / load job.json atomically. Load returns nullopt when the job does not
// exist or the file is invalid.
bool SaveJob(const Job& job);
std::optional<Job> LoadJob(const std::string& id);

// IDs of all job directories containing a job.json, sorted ascending (oldest first).
std::vector<std::string> ListJobIds();

// Exclusive advisory lock on one stage of one job (flock on POSIX, LockFileEx
// on Windows). Held until destroyed or the process dies.
class StageLock {
 public:
  // Returns nullptr when the stage is already locked by another holder (in this
  // or another process), the job directory does not exist or the lock file cannot be opened.
  static std::unique_ptr<StageLock> TryAcquire(const std::string& id, Stage stage);
  ~StageLock();
  StageLock(const StageLock&) = delete;
  StageLock& operator=(const StageLock&) = delete;

 private:
  StageLock() = default;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// True when the job says it is being recorded but no recorder holds the record stage any more
// (killed or crashed), so no more audio will come and the committed audio is all there is. A
// recorder holds its stage lock for as long as it runs; the system releases it when it dies.
bool RecordInterrupted(const std::string& id);

}  // namespace tinto::jobs

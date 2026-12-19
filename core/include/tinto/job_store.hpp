#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "tinto/job.hpp"

// On-disk job store under <TINTO_HOME or ~/.tinto>/jobs/<id>/: atomic job.json
// writes, unique sortable job IDs, and a cross-process advisory lock per stage.
namespace tinto::jobs {

std::filesystem::path JobsDir();                          // <home>/jobs
std::filesystem::path JobDir(const std::string& id);      // <home>/jobs/<id>
std::filesystem::path JobFile(const std::string& id);     // <home>/jobs/<id>/job.json

// "<UTC YYYYMMDDTHHMMSSZ>-<8 hex random>": unique and sorts by creation time
// (lexicographic order == chronological order, ties broken randomly).
std::string NewJobId(std::chrono::system_clock::time_point now =
                         std::chrono::system_clock::now());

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

// Reload job.json, apply `edit`, save, under one process-wide mutex so concurrent
// workers of different stages never clobber each other's fields. Returns false
// when the job cannot be loaded, `edit` returns false (nothing is saved), or the
// save fails.
bool UpdateJob(const std::string& id, const std::function<bool(Job&)>& edit);

// IDs of all job directories containing a job.json, sorted ascending (oldest first).
std::vector<std::string> ListJobIds();

// Exclusive advisory lock on one stage of one job (flock on POSIX, LockFileEx
// on Windows). Held until destroyed or the process dies.
class StageLock {
 public:
  // Returns nullptr when the stage is already locked by another holder (in this
  // or another process) or the lock file cannot be opened.
  static std::unique_ptr<StageLock> TryAcquire(const std::string& id, Stage stage);
  ~StageLock();
  StageLock(const StageLock&) = delete;
  StageLock& operator=(const StageLock&) = delete;

 private:
  StageLock() = default;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace tinto::jobs

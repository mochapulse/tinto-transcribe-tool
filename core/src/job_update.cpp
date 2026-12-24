#include "tinto/job_update.hpp"

#include <filesystem>
#include <mutex>

#include "tinto/job_store.hpp"

#include "file_lock.hpp"

namespace tinto::jobs {

bool UpdateJob(const std::string& id, const std::function<bool(Job&)>& edit) {
  static std::mutex mutex;
  std::lock_guard<std::mutex> guard(mutex);
  const auto directory = JobDir(id);
  // Hold the lock across the read-modify-write in every stage process. The directory is never
  // created here: a late writer must not bring back a deleted job.
  FileLock file_lock(directory / "job.lock");
  if (!file_lock.locked()) return false;
  auto job = LoadJob(id);
  if (!job) return false;
  if (!edit(*job)) return false;
  return SaveJob(*job);
}

}  // namespace tinto::jobs

#include "tinto/job_update.hpp"

#include <mutex>

#include "tinto/job_store.hpp"

namespace tinto::jobs {

bool UpdateJob(const std::string& id, const std::function<bool(Job&)>& edit) {
  static std::mutex mutex;
  std::lock_guard<std::mutex> guard(mutex);
  auto job = LoadJob(id);
  if (!job) return false;
  if (!edit(*job)) return false;
  return SaveJob(*job);
}

}  // namespace tinto::jobs

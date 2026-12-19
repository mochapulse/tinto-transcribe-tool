#pragma once

#include <functional>
#include <string>

#include "tinto/job.hpp"

// Shared job.json read-modify-write used by every stage worker.
namespace tinto::jobs {

// Reload job.json, apply `edit`, save it atomically, all under one process-wide
// mutex and an exclusive file lock (<job>/job.lock), so fields owned by other
// stages are never clobbered, whether they run in this process or in another
// stage worker process.
// Returns false when the job cannot be loaded, `edit` returns false, or the
// save fails.
bool UpdateJob(const std::string& id, const std::function<bool(Job&)>& edit);

}  // namespace tinto::jobs

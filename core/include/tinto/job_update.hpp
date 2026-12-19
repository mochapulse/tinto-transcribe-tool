#pragma once

#include <functional>
#include <string>

#include "tinto/job.hpp"

// Shared job.json read-modify-write used by every stage worker.
namespace tinto::jobs {

// Reload job.json, apply `edit`, save it atomically, all under one process-wide
// mutex so fields owned by other stages (in this process) are never clobbered.
// Returns false when the job cannot be loaded, `edit` returns false, or the
// save fails.
bool UpdateJob(const std::string& id, const std::function<bool(Job&)>& edit);

}  // namespace tinto::jobs

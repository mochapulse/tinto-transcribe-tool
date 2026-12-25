#pragma once

#include <optional>
#include <string>

// Default names of jobs created without one: "Untitled_<n>".
namespace tinto::jobs {

// Reserves the next default name, "Untitled_<n>". The number is one more than the highest of
// the counter stored under tinto's home and of every "Untitled_<n>" job, trashed ones included,
// so it is never handed out twice, not even after a purge of the trash. Safe across threads and
// processes. Returns nullopt, never throws, when a number cannot be reserved; the job can then
// be created unnamed.
std::optional<std::string> ReserveDefaultJobName() noexcept;

}  // namespace tinto::jobs

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Deleted job data is moved to <home>/trash/<entry>/ and purged after the retention period.
// An entry holds entry.json (job, what was deleted, when, which files), the moved data under
// data/ and, for a partial deletion, before.json (job.json as it was). Links are moved or
// removed as links; nothing is read, moved or removed through one.
namespace tinto::jobs {

enum class TrashKind { kJob, kTranscript, kAudio };
const char* ToString(TrashKind kind);

inline constexpr std::int64_t kTrashRetentionMs = 15LL * 24 * 60 * 60 * 1000;

std::filesystem::path TrashDir();  // <home>/trash

struct TrashResult {
  std::string error;  // empty on success
  TrashKind kind = TrashKind::kJob;
  std::string entry;  // trash entry; empty when only stage state had to be cleared
  bool ok() const { return error.empty(); }
};

// Both refuse, changing nothing, while a worker of the job is active. `id` must be a valid
// job ID.
TrashResult MoveToTrash(const std::string& id, TrashKind kind);

// Brings back the newest entry of the job, or the newest of `kind`; with `entry`, only the entry
// of that name, which must match the job and the kind. Fails, changing nothing, when it would
// overwrite existing data.
TrashResult RestoreFromTrash(const std::string& id, std::optional<TrashKind> kind,
                             const std::optional<std::string>& entry = std::nullopt);

// Removes the entries deleted more than the retention period before `now_ms`. Does nothing
// while another process is using the trash. Returns one warning per entry it could not remove.
std::vector<std::string> PurgeTrash(std::int64_t now_ms);

}  // namespace tinto::jobs

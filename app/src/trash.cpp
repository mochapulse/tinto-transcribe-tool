// Delete and restore through the trash, its listing and its purge.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "internal.hpp"
#include "json.hpp"
#include "tinto/app/app.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_trash.hpp"
#include "tinto/timestamp.hpp"

namespace tinto::app {

namespace {

tinto::jobs::TrashKind ToKind(DeleteTarget target) {
  switch (target) {
    case DeleteTarget::kJob: return tinto::jobs::TrashKind::kJob;
    case DeleteTarget::kTranscript: return tinto::jobs::TrashKind::kTranscript;
    case DeleteTarget::kAudio: return tinto::jobs::TrashKind::kAudio;
  }
  return tinto::jobs::TrashKind::kJob;
}

DeleteTarget ToTarget(tinto::jobs::TrashKind kind) {
  switch (kind) {
    case tinto::jobs::TrashKind::kJob: return DeleteTarget::kJob;
    case tinto::jobs::TrashKind::kTranscript: return DeleteTarget::kTranscript;
    case tinto::jobs::TrashKind::kAudio: return DeleteTarget::kAudio;
  }
  return DeleteTarget::kJob;
}

TrashResult ResultOf(const std::string& command, const std::string& job_id,
                     const tinto::jobs::TrashResult& done) {
  TrashResult result;
  result.target = ToTarget(done.kind);
  if (!done.ok()) {
    result.outcome = Failure(command + ": " + done.error);
    return result;
  }
  result.job_id = job_id;
  result.trash_id = done.entry;
  return result;
}

namespace fs = std::filesystem;

// Nothing in the trash is read through a link (see core's job_trash).
bool IsRealDirectory(const fs::path& path) {
  std::error_code ec;
  return fs::symlink_status(path, ec).type() == fs::file_type::directory;
}

std::string ReadRegularFile(const fs::path& path) {
  std::error_code ec;
  if (fs::symlink_status(path, ec).type() != fs::file_type::regular) return {};
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Reads <entry>/entry.json. False for anything that is not an entry a restore would accept.
bool ReadEntry(const fs::path& dir, TrashEntry& entry, std::int64_t& deleted_ms) {
  const auto doc = nlohmann::json::parse(ReadRegularFile(dir / "entry.json"), nullptr, false);
  if (!doc.is_object()) return false;
  const auto text = [&](const char* key) {
    const auto it = doc.find(key);
    return it != doc.end() && it->is_string() ? it->get<std::string>() : std::string();
  };
  const auto kind = text("kind");
  const auto target = ParseDeleteTarget(kind);
  if (!target && kind != "job") return false;
  entry.target = target.value_or(DeleteTarget::kJob);
  entry.job_id = text("job_id");
  entry.deleted_at = text("deleted_at");
  const auto deleted = tinto::time::ParseUtc(entry.deleted_at);
  if (!deleted || !internal::ValidId(entry.job_id)) return false;
  deleted_ms = *deleted;
  entry.trash_id = dir.filename().u8string();
  return true;
}

}  // namespace

TrashListResult App::ListTrash() {
  TrashListResult result;
  const auto trash = tinto::jobs::TrashDir();
  const auto now = tinto::time::NowMs();
  constexpr std::int64_t kDayMs = 24LL * 60 * 60 * 1000;
  std::vector<std::pair<std::int64_t, TrashEntry>> found;
  std::error_code ec;
  if (!fs::is_directory(trash, ec)) return result;
  for (fs::directory_iterator it(trash, ec), end; !ec && it != end; it.increment(ec)) {
    // Dot names are the lock file and entries being purged.
    if (!IsRealDirectory(it->path()) || it->path().filename().u8string().rfind('.', 0) == 0) continue;
    TrashEntry entry;
    std::int64_t deleted_ms = 0;
    if (!ReadEntry(it->path(), entry, deleted_ms)) continue;
    const auto left = deleted_ms + tinto::jobs::kTrashRetentionMs - now;
    entry.days_left = left > 0 ? static_cast<int>((left + kDayMs - 1) / kDayMs) : 0;
    // A deleted job keeps its job.json in the entry; a partial deletion leaves the job in place.
    if (entry.target == DeleteTarget::kJob && IsRealDirectory(it->path() / "data")) {
      const auto job = tinto::FromJson(ReadRegularFile(it->path() / "data" / "job.json"));
      if (job) entry.name = job->name;
    } else if (const auto job = tinto::jobs::LoadJob(entry.job_id)) {
      entry.name = job->name;
    }
    found.emplace_back(deleted_ms, std::move(entry));
  }
  if (ec) {
    result.outcome = Failure("trash: cannot read " + trash.string() + ": " + ec.message());
    return result;
  }
  std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
    return a.first != b.first ? a.first > b.first : a.second.trash_id > b.second.trash_id;
  });
  // A partial deletion of a job that was deleted afterwards takes its name from that entry. Every
  // name is filled in before any entry is moved out of `found`.
  for (auto& [ms, entry] : found) {
    for (const auto& [other_ms, other] : found) {
      if (entry.name.empty() && other.job_id == entry.job_id && other.target == DeleteTarget::kJob) {
        entry.name = other.name;
      }
    }
  }
  for (auto& [ms, entry] : found) result.entries.push_back(std::move(entry));
  return result;
}

TrashResult App::Delete(const DeleteRequest& request) {
  // The ID names a directory: an invalid one is never joined to a path.
  if (!internal::ValidId(request.job_id)) {
    TrashResult result;
    result.outcome = Failure("delete: job " + request.job_id + " not found");
    return result;
  }
  return ResultOf("delete", request.job_id,
                  tinto::jobs::MoveToTrash(request.job_id, ToKind(request.target)));
}

TrashResult App::Restore(const RestoreRequest& request) {
  if (!internal::ValidId(request.job_id)) {
    TrashResult result;
    result.outcome = Failure("restore: job " + request.job_id + " not found");
    return result;
  }
  std::optional<tinto::jobs::TrashKind> kind;
  if (request.target) kind = ToKind(*request.target);
  return ResultOf("restore", request.job_id,
                  tinto::jobs::RestoreFromTrash(request.job_id, kind, request.trash_id));
}

std::vector<std::string> App::PurgeTrash() {
  return tinto::jobs::PurgeTrash(tinto::time::NowMs());
}

}  // namespace tinto::app

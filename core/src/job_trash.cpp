#include "tinto/job_trash.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iterator>
#include <memory>
#include <system_error>
#include <thread>
#include <tuple>
#include <utility>

#include "file_lock.hpp"
#include "json.hpp"
#include "tinto/job_process.hpp"
#include "tinto/job_store.hpp"
#include "tinto/paths.hpp"
#include "tinto/timestamp.hpp"

namespace tinto::jobs {

namespace fs = std::filesystem;

namespace {

using json = nlohmann::ordered_json;

constexpr const char* kPurging = ".purging-";

bool Exists(const fs::path& path) {
  std::error_code ec;
  const auto type = fs::symlink_status(path, ec).type();
  return type != fs::file_type::not_found && type != fs::file_type::none;
}

// A real directory: not a symlink and, on Windows, not a junction.
bool IsDirectory(const fs::path& path) {
  std::error_code ec;
  return fs::symlink_status(path, ec).type() == fs::file_type::directory;
}

bool Transient(const std::error_code& ec) {
#ifdef _WIN32
  return ec.value() == ERROR_ACCESS_DENIED || ec.value() == ERROR_SHARING_VIOLATION ||
         ec.value() == ERROR_LOCK_VIOLATION;
#else
  (void)ec;
  return false;
#endif
}

// Renames, waiting for the moment a reader (or a virus scanner) keeps a file of it open,
// which makes a rename fail on Windows.
bool Move(const fs::path& from, const fs::path& to, std::string& error) {
  std::error_code ec;
  for (int attempt = 0;; ++attempt) {
    fs::rename(from, to, ec);
    if (!ec) return true;
    if (!Transient(ec) || attempt >= 200) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  error = "cannot move " + from.string() + " to " + to.string() + ": " + ec.message();
  return false;
}

std::optional<std::string> ReadText(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// The locks a deletion or restore of an existing job holds: every stage lock, so no worker
// can start, then job.lock, so no other writer of job.json runs.
struct JobLocks {
  std::array<std::unique_ptr<StageLock>, 3> stages;
  std::unique_ptr<FileLock> job;
  void Release() {
    job.reset();
    for (auto& stage : stages) stage.reset();
  }
};

std::string LockJob(const std::string& id, JobLocks& locks) {
  for (const Stage stage : kAllStages) {
    if (IsStageWorkerAlive(id, stage)) {
      return std::string(tinto::ToString(stage)) + " of job " + id + " is running (PID " +
             std::to_string(ReadStagePid(id, stage)) + "); stop it first with 'tinto stop " + id +
             " --stage " + tinto::ToString(stage) + "'";
    }
  }
  for (const Stage stage : kAllStages) {
    auto& lock = locks.stages[static_cast<std::size_t>(stage)];
    lock = StageLock::TryAcquire(id, stage);
    if (!lock) {
      return std::string(tinto::ToString(stage)) + " of job " + id +
             " is locked by a worker; try again when it has finished";
    }
  }
  locks.job = std::make_unique<FileLock>(JobDir(id) / "job.lock");
  if (!locks.job->locked()) return "cannot lock job " + id;
  return {};
}

struct Entry {
  fs::path dir;
  std::string job_id;
  TrashKind kind = TrashKind::kJob;
  std::int64_t deleted_ms = 0;
  std::vector<std::string> files;  // relative to the job directory
};

std::optional<Entry> LoadEntry(const fs::path& dir) {
  const auto text = ReadText(dir / "entry.json");
  if (!text) return std::nullopt;
  const auto doc = json::parse(*text, nullptr, false);
  if (!doc.is_object()) return std::nullopt;
  Entry entry;
  entry.dir = dir;
  try {
    entry.job_id = doc.at("job_id").get<std::string>();
    const auto kind = doc.at("kind").get<std::string>();
    if (kind == "transcript") entry.kind = TrashKind::kTranscript;
    else if (kind == "audio") entry.kind = TrashKind::kAudio;
    else if (kind != "job") return std::nullopt;
    const auto deleted = time::ParseUtc(doc.at("deleted_at").get<std::string>());
    if (!deleted) return std::nullopt;
    entry.deleted_ms = *deleted;
    entry.files = doc.at("files").get<std::vector<std::string>>();
  } catch (const json::exception&) {
    return std::nullopt;
  }
  // A file list is only ever followed inside the job directory.
  for (const auto& file : entry.files) {
    const auto path = fs::u8path(file);
    if (path.empty() || path.has_root_path() ||
        std::find(path.begin(), path.end(), fs::path("..")) != path.end()) {
      return std::nullopt;
    }
  }
  return entry;
}

// Creates a new entry and describes it before any data moves, so an interrupted deletion
// leaves an entry that can still be restored.
bool CreateEntry(Entry& entry, std::string& error) {
  const auto reservation = ReserveTimestampDirectory(TrashDir());
  if (!reservation) {
    error = "cannot create a trash entry under " + TrashDir().string();
    return false;
  }
  entry.dir = TrashDir() / reservation->id;
  entry.deleted_ms = reservation->utc_ms;
  const json doc = {{"version", 1},
                    {"job_id", entry.job_id},
                    {"kind", ToString(entry.kind)},
                    {"deleted_at", time::FormatUtc(entry.deleted_ms)},
                    {"files", entry.files}};
  if (WriteFileAtomic(entry.dir / "entry.json", doc.dump(2))) return true;
  error = "cannot write " + (entry.dir / "entry.json").string();
  return false;
}

void Drop(const Entry& entry) {
  std::error_code ec;
  fs::remove_all(entry.dir, ec);
}

// Drops the entry of a failed deletion, unless a rollback left files in it: those are the only
// copy. False when the entry is kept.
bool DropIfEmpty(const Entry& entry) {
  for (const auto& file : entry.files) {
    if (Exists(entry.dir / "data" / fs::u8path(file))) return false;
  }
  Drop(entry);
  return true;
}

// The trash itself may be a link the user made; nothing inside it is followed.
bool HasTrash() {
  std::error_code ec;
  return fs::is_directory(TrashDir(), ec);
}

std::string Stranded(const Entry& entry) {
  return "; some files could not be moved back and are kept in " + entry.dir.string() +
         "; bring them back with 'tinto restore " + entry.job_id + " " + ToString(entry.kind) + "'";
}

// Moves each file from one tree to the other; on failure moves back what had moved.
bool MoveFiles(const std::vector<std::string>& files, const fs::path& from, const fs::path& to,
               std::string& error) {
  std::vector<std::string> moved;
  for (const auto& file : files) {
    const auto source = from / fs::u8path(file);
    if (!Exists(source)) continue;  // an interrupted deletion never moved it
    const auto target = to / fs::u8path(file);
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    if (!Move(source, target, error)) {
      std::string ignored;
      for (const auto& done : moved) Move(to / fs::u8path(done), from / fs::u8path(done), ignored);
      return false;
    }
    moved.push_back(file);
  }
  return true;
}

// The transcription runs and every alignment output, which carries transcript text.
std::vector<std::string> TranscriptFiles(const fs::path& job) {
  std::vector<std::string> files;
  if (Exists(job / "transcribe")) files.push_back("transcribe");
  if (!IsDirectory(job / "diarize")) return files;
  std::error_code ec;
  for (fs::directory_iterator it(job / "diarize", ec), end; !ec && it != end; it.increment(ec)) {
    if (!IsDirectory(it->path())) continue;
    for (const char* name : {"aligned.md", "aligned.json", "aligned.md.tmp", "aligned.json.tmp"}) {
      if (Exists(it->path() / name)) {
        files.push_back("diarize/" + it->path().filename().u8string() + "/" + name);
      }
    }
  }
  return files;
}

std::string CheckJobDirectory(const std::string& id) {
  const auto dir = JobDir(id);
  if (!Exists(dir)) return "job " + id + " not found";
  if (!IsDirectory(dir)) {
    return dir.string() + " is a link, not a job directory; tinto does not follow it";
  }
  if (!Exists(JobFile(id))) return "job " + id + " not found";
  return {};
}

TrashResult TrashWholeJob(const std::string& id) {
  TrashResult result;
  JobLocks locks;
  if (result.error = LockJob(id, locks); !result.ok()) return result;
  // No worker is alive, so published PIDs are stale; a restore must not bring them back.
  std::error_code ec;
  for (const Stage stage : kAllStages) fs::remove(StagePidPath(id, stage), ec);
  Entry entry;
  entry.job_id = id;
  if (!CreateEntry(entry, result.error)) return result;
#ifdef _WIN32
  // A directory with open files cannot be renamed. A worker that opens one now makes the
  // rename fail, so releasing the locks first cannot lose a running job.
  locks.Release();
#endif
  if (!Move(JobDir(id), entry.dir / "data", result.error)) {
    Drop(entry);
    return result;
  }
  result.entry = entry.dir.filename().string();
  return result;
}

TrashResult TrashPart(const std::string& id, TrashKind kind) {
  TrashResult result;
  result.kind = kind;
  JobLocks locks;
  if (result.error = LockJob(id, locks); !result.ok()) return result;
  auto job = LoadJob(id);
  if (!job) {
    result.error = "job " + id + " has a job.json that cannot be read";
    return result;
  }
  const Job before = *job;
  const auto dir = JobDir(id);
  Entry entry;
  entry.job_id = id;
  entry.kind = kind;
  if (kind == TrashKind::kAudio) {
    if (!Exists(dir / "audio.wav")) {
      result.error = job->audio_deleted ? "the audio of job " + id + " was already deleted"
                                        : "job " + id + " has no audio to delete";
      return result;
    }
    entry.files = {"audio.wav"};
    job->audio_deleted = true;
  } else {
    entry.files = TranscriptFiles(dir);
    const auto& stage = before.transcribe;
    if (entry.files.empty() && stage.state == JobState::kPending && stage.checkpoint.empty()) {
      result.error = "job " + id + " has no transcript to delete";
      return result;
    }
    job->transcribe = StageStatus{};
    job->transcription_model.clear();
    // A worker that crashed earlier must not read as one that never started.
    std::error_code marker_error;
    fs::remove(dir / "transcribe.worker", marker_error);
  }
  if (!entry.files.empty()) {
    if (!CreateEntry(entry, result.error)) return result;
    if (!WriteFileAtomic(entry.dir / "before.json", ToJson(before)) ||
        !MoveFiles(entry.files, dir, entry.dir / "data", result.error)) {
      if (result.ok()) result.error = "cannot write " + (entry.dir / "before.json").string();
      if (!DropIfEmpty(entry)) result.error += Stranded(entry);
      return result;
    }
    result.entry = entry.dir.filename().string();
  }
  if (!SaveJob(*job)) {
    result.error = "cannot update job " + id;
    std::string ignored;
    if (!entry.files.empty()) {
      MoveFiles(entry.files, entry.dir / "data", dir, ignored);
      if (!DropIfEmpty(entry)) result.error += Stranded(entry);
    }
  }
  return result;
}

TrashResult RestoreJob(const Entry& entry) {
  TrashResult result;
  const auto target = JobDir(entry.job_id);
  if (Exists(target)) {
    result.error = "job " + entry.job_id + " already exists; nothing was restored";
    return result;
  }
  if (!IsDirectory(entry.dir / "data")) {
    result.error = "the trash entry " + entry.dir.string() + " holds no job";
    return result;
  }
  std::error_code ec;
  fs::create_directories(JobsDir(), ec);
  if (!Move(entry.dir / "data", target, result.error)) return result;
  result.entry = entry.dir.filename().string();
  Drop(entry);
  return result;
}

TrashResult RestorePart(const Entry& entry) {
  TrashResult result;
  result.kind = entry.kind;
  const auto& id = entry.job_id;
  if (!CheckJobDirectory(id).empty()) {
    result.error = "job " + id + " is not there; restore the whole job first";
    return result;
  }
  JobLocks locks;
  if (result.error = LockJob(id, locks); !result.ok()) return result;
  auto job = LoadJob(id);
  const auto saved = ReadText(entry.dir / "before.json");
  const auto before = saved ? FromJson(*saved) : std::nullopt;
  if (!job || !before) {
    result.error = !job ? "job " + id + " has a job.json that cannot be read"
                        : "the trash entry " + entry.dir.string() + " cannot be read";
    return result;
  }
  const auto dir = JobDir(id);
  const auto data = entry.dir / "data";
  std::error_code ec;
  for (const auto& file : entry.files) {
    const auto relative = fs::u8path(file);
    if (!Exists(data / relative)) continue;
    fs::path parent = dir;
    for (const auto& part : relative.parent_path()) {
      parent /= part;
      if (Exists(parent) && !IsDirectory(parent)) {
        result.error = parent.string() + " is not a directory; nothing was restored";
        return result;
      }
    }
    // An empty directory is not data and may be replaced.
    const auto target = dir / relative;
    if (IsDirectory(target) && fs::is_empty(target, ec)) fs::remove(target, ec);
    if (Exists(target)) {
      result.error = "restoring would overwrite " + target.string() + "; nothing was restored";
      return result;
    }
  }
  if (!MoveFiles(entry.files, data, dir, result.error)) return result;
  if (entry.kind == TrashKind::kAudio) {
    job->audio_deleted = false;
  } else {
    job->transcribe = before->transcribe;
    job->transcription_model = before->transcription_model;
  }
  if (!SaveJob(*job)) {
    result.error = "cannot update job " + id;
    std::string ignored;
    MoveFiles(entry.files, dir, data, ignored);
    return result;
  }
  result.entry = entry.dir.filename().string();
  Drop(entry);
  return result;
}

}  // namespace

const char* ToString(TrashKind kind) {
  switch (kind) {
    case TrashKind::kJob: return "job";
    case TrashKind::kTranscript: return "transcript";
    case TrashKind::kAudio: return "audio";
  }
  return "job";
}

fs::path TrashDir() { return paths::home() / "trash"; }

TrashResult MoveToTrash(const std::string& id, TrashKind kind) {
  TrashResult result;
  result.kind = kind;
  if (result.error = CheckJobDirectory(id); !result.ok()) return result;
  std::error_code ec;
  fs::create_directories(TrashDir(), ec);
  // Taken before any job lock, here and in a restore.
  FileLock trash(TrashDir() / ".lock");
  if (!trash.locked()) {
    result.error = "cannot lock the trash under " + TrashDir().string();
    return result;
  }
  return kind == TrashKind::kJob ? TrashWholeJob(id) : TrashPart(id, kind);
}

TrashResult RestoreFromTrash(const std::string& id, std::optional<TrashKind> kind,
                             const std::optional<std::string>& entry_name) {
  TrashResult result;
  if (kind) result.kind = *kind;
  const std::string nothing =
      entry_name ? "trash entry " + *entry_name + " of job " + id + " is not in the trash"
                 : "no " + std::string(kind ? ToString(*kind) : "data") + " of job " + id +
                       " is in the trash";
  if (!HasTrash()) {
    result.error = nothing;
    return result;
  }
  FileLock trash(TrashDir() / ".lock");
  if (!trash.locked()) {
    result.error = "cannot lock the trash under " + TrashDir().string();
    return result;
  }
  std::optional<Entry> newest;
  std::error_code ec;
  for (fs::directory_iterator it(TrashDir(), ec), end; !ec && it != end; it.increment(ec)) {
    if (!IsDirectory(it->path()) || it->path().filename().string().rfind('.', 0) == 0) continue;
    // Compared with the listed names, so a given name is never followed as a path.
    if (entry_name && it->path().filename().u8string() != *entry_name) continue;
    auto entry = LoadEntry(it->path());
    if (!entry || entry->job_id != id || (kind && entry->kind != *kind)) continue;
    // Entry names carry milliseconds and order deletions made within one second.
    if (!newest || std::make_tuple(entry->deleted_ms, entry->dir.filename()) >
                       std::make_tuple(newest->deleted_ms, newest->dir.filename())) {
      newest = std::move(entry);
    }
  }
  if (!newest) {
    result.error = nothing;
    return result;
  }
  return newest->kind == TrashKind::kJob ? RestoreJob(*newest) : RestorePart(*newest);
}

std::vector<std::string> PurgeTrash(std::int64_t now_ms) {
  std::vector<std::string> warnings;
  if (!HasTrash()) return warnings;
  // Never wait: a later command purges what this one leaves.
  FileLock trash(TrashDir() / ".lock", false);
  if (!trash.locked()) return warnings;
  std::vector<fs::path> entries;
  std::error_code ec;
  for (fs::directory_iterator it(TrashDir(), ec), end; !ec && it != end; it.increment(ec)) {
    if (IsDirectory(it->path())) entries.push_back(it->path());
  }
  if (ec) warnings.push_back("cannot read " + TrashDir().string() + ": " + ec.message());
  for (auto path : entries) {
    const auto name = path.filename().string();
    if (name.rfind(kPurging, 0) != 0) {
      const auto entry = LoadEntry(path);
      if (!entry) {
        // Left by a deletion interrupted before it described itself, when empty. Anything
        // else cannot be dated, so it is kept.
        fs::remove(path, ec);
        continue;
      }
      if (now_ms - entry->deleted_ms <= kTrashRetentionMs) continue;
      // Renamed first, so a removal cut short is never offered to a restore.
      const auto doomed = TrashDir() / (kPurging + name);
      std::string error;
      if (!Move(path, doomed, error)) {
        warnings.push_back(error);
        continue;
      }
      path = doomed;
    }
    fs::remove_all(path, ec);
    if (ec) warnings.push_back("cannot purge " + path.string() + ": " + ec.message());
  }
  return warnings;
}

}  // namespace tinto::jobs

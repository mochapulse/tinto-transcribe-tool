#include "tinto/job_store.hpp"

#include <algorithm>
#include <cstdio>
#include <chrono>
#include <fstream>
#include <thread>
#include <sstream>
#include <system_error>

#include "tinto/paths.hpp"
#include "tinto/timestamp.hpp"
#include "tinto/version.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace tinto::jobs {

namespace fs = std::filesystem;

namespace {

// Flush file contents to stable storage before the rename.
bool SyncAndClose(std::FILE* f) {
  bool ok = std::fflush(f) == 0;
#ifdef _WIN32
  ok = ok && _commit(_fileno(f)) == 0;
#else
  ok = ok && fsync(fileno(f)) == 0;
#endif
  return std::fclose(f) == 0 && ok;
}

#ifdef _WIN32
// A handle opened without FILE_SHARE_DELETE (any plain reader of the file) makes the replacing rename
// fail with a sharing or access violation, and a reader that opens the file at the instant of the
// replace can hit one too. Both are transient: wait for them, for about two seconds at most.
bool TransientSharingError(DWORD error) {
  return error == ERROR_ACCESS_DENIED || error == ERROR_SHARING_VIOLATION ||
         error == ERROR_LOCK_VIOLATION;
}

bool ReplaceFile(const fs::path& from, const fs::path& to) {
  for (int attempt = 0; attempt < 400; ++attempt) {
    if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
      return true;
    }
    if (!TransientSharingError(GetLastError())) return false;
    Sleep(5);
  }
  return false;
}
#endif

// Whole file as bytes. On Windows the handle allows concurrent writers and renames (FILE_SHARE_DELETE),
// so a reader never blocks the atomic replace of the file it reads.
bool ReadWholeFile(const fs::path& path, std::string* out) {
#ifdef _WIN32
  for (int attempt = 0; attempt < 400; ++attempt) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
      if (!TransientSharingError(GetLastError())) return false;
      Sleep(5);
      continue;
    }
    out->clear();
    char buffer[8192];
    DWORD got = 0;
    bool ok = true;
    while (true) {
      if (!ReadFile(h, buffer, sizeof buffer, &got, nullptr)) { ok = false; break; }
      if (got == 0) break;
      out->append(buffer, got);
    }
    CloseHandle(h);
    return ok;
  }
  return false;
#else
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream buf;
  buf << in.rdbuf();
  *out = buf.str();
  return true;
#endif
}

}  // namespace

fs::path JobsDir() { return paths::home() / "jobs"; }
fs::path JobDir(const std::string& id) { return JobsDir() / id; }
fs::path JobFile(const std::string& id) { return JobDir(id) / "job.json"; }

std::optional<Reservation> ReserveTimestampDirectory(
    const fs::path& parent, const std::function<std::int64_t()>& now) {
  using namespace std::chrono;
  std::error_code ec;
  fs::create_directories(parent, ec);
  if (ec) return std::nullopt;

  const auto deadline = steady_clock::now() + seconds(1);
  std::string previous;
  do {
    const auto instant = now();
    const auto id = time::DirectoryName(instant);
    if (id.empty()) return std::nullopt;
    if (id != previous) {
      // A single mkdir claims this name across threads and processes.
      if (fs::create_directory(parent / id, ec)) return Reservation{id, instant};
      if (ec && ec != std::errc::file_exists) return std::nullopt;
      previous = id;
    }
    std::this_thread::sleep_for(milliseconds(1));
  } while (steady_clock::now() < deadline);
  return std::nullopt;
}

std::optional<Reservation> ReserveTimestampDirectory(const fs::path& parent) {
  return ReserveTimestampDirectory(parent, time::NowMs);
}

fs::path TempPathFor(const fs::path& path) {
  fs::path tmp = path;
  tmp += ".tmp";
  return tmp;
}

bool WriteFileAtomic(const fs::path& path, const std::string& content) {
  const fs::path tmp = TempPathFor(path);
  std::FILE* f = std::fopen(tmp.string().c_str(), "wb");
  if (f == nullptr) return false;
  const bool wrote = std::fwrite(content.data(), 1, content.size(), f) == content.size();
  const bool synced = SyncAndClose(f);
  std::error_code ec;
  if (!wrote || !synced) {
    fs::remove(tmp, ec);
    return false;
  }
#ifdef _WIN32
  const bool renamed = ReplaceFile(tmp, path);
#else
  fs::rename(tmp, path, ec);  // replaces an existing file
  const bool renamed = !ec;
#endif
  if (!renamed) {
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

bool CreateJob(Job& job) {
  const auto reservation = ReserveTimestampDirectory(JobsDir());
  if (!reservation) return false;
  job.id = reservation->id;
  job.tinto_version = kVersion;
  job.created = time::FormatUtc(reservation->utc_ms);
  if (SaveJob(job)) return true;
  std::error_code ec;
  fs::remove_all(JobDir(job.id), ec);
  return false;
}

bool SaveJob(const Job& job) {
  if (job.id.empty()) return false;
  return WriteFileAtomic(JobFile(job.id), ToJson(job));
}

std::optional<Job> LoadJob(const std::string& id) {
  std::string text;
  if (!ReadWholeFile(JobFile(id), &text)) return std::nullopt;
  return FromJson(text);
}

std::vector<std::string> ListJobIds() {
  using Entry = std::pair<std::optional<std::int64_t>, std::string>;
  std::vector<Entry> entries;
  std::error_code ec;
  for (fs::directory_iterator it(JobsDir(), ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code fec;
    if (it->is_directory(fec) && fs::exists(it->path() / "job.json", fec)) {
      auto id = it->path().filename().string();
      const auto job = LoadJob(id);
      entries.emplace_back(job ? time::ParseUtc(job->created) : std::nullopt, std::move(id));
    }
  }
  std::sort(entries.begin(), entries.end());
  std::vector<std::string> ids;
  ids.reserve(entries.size());
  for (auto& entry : entries) ids.push_back(std::move(entry.second));
  return ids;
}

struct StageLock::Impl {
#ifdef _WIN32
  HANDLE handle = INVALID_HANDLE_VALUE;
#else
  int fd = -1;
#endif
};

std::unique_ptr<StageLock> StageLock::TryAcquire(const std::string& id, Stage stage) {
  // Fails for a missing job: a late worker must not bring back a deleted one.
  const fs::path lock_path = JobDir(id) / (std::string(ToString(stage)) + ".lock");
  auto impl = std::make_unique<Impl>();
#ifdef _WIN32
  HANDLE h = CreateFileW(lock_path.c_str(), GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return nullptr;
  OVERLAPPED ov{};
  if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov)) {
    CloseHandle(h);
    return nullptr;
  }
  impl->handle = h;
#else
  int fd = ::open(lock_path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
  if (fd < 0) return nullptr;
  if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
    ::close(fd);
    return nullptr;
  }
  impl->fd = fd;
#endif
  std::unique_ptr<StageLock> lock(new StageLock());
  lock->impl_ = std::move(impl);
  return lock;
}

StageLock::~StageLock() {
  if (!impl_) return;
#ifdef _WIN32
  if (impl_->handle != INVALID_HANDLE_VALUE) {
    OVERLAPPED ov{};
    UnlockFileEx(impl_->handle, 0, 1, 0, &ov);
    CloseHandle(impl_->handle);
  }
#else
  if (impl_->fd >= 0) {
    ::flock(impl_->fd, LOCK_UN);
    ::close(impl_->fd);
  }
#endif
}

namespace {

// Whether no worker holds the stage. The check takes the lock shared, so that any number of
// checks made at once succeed together and none of them looks like a worker to another.
bool NoStageWorkerHolds(const std::string& id, Stage stage) {
  const fs::path lock_path = JobDir(id) / (std::string(ToString(stage)) + ".lock");
#ifdef _WIN32
  HANDLE h = CreateFileW(lock_path.c_str(), GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  OVERLAPPED ov{};
  const bool free = LockFileEx(h, LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov) != 0;
  if (free) UnlockFileEx(h, 0, 1, 0, &ov);
  CloseHandle(h);
#else
  const int fd = ::open(lock_path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
  if (fd < 0) return false;
  const bool free = ::flock(fd, LOCK_SH | LOCK_NB) == 0;
  if (free) ::flock(fd, LOCK_UN);
  ::close(fd);
#endif
  return free;
}

}  // namespace

bool RecordInterrupted(const std::string& id) {
  const auto running = [&] {
    const auto job = LoadJob(id);
    return job && job->record.state == JobState::kRunning;
  };
  if (!running()) return false;
  // Read again once it is free: a recorder writes its final state before releasing the lock.
  return NoStageWorkerHolds(id, Stage::kRecord) && running();
}

}  // namespace tinto::jobs

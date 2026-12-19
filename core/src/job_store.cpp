#include "tinto/job_store.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>
#include <system_error>

#include "tinto/paths.hpp"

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

std::tm UtcTm(std::time_t t) {
  std::tm tm{};
#ifdef _WIN32
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  return tm;
}

std::string FormatUtc(std::chrono::system_clock::time_point now, const char* fmt) {
  const std::tm tm = UtcTm(std::chrono::system_clock::to_time_t(now));
  char buf[64];
  std::strftime(buf, sizeof(buf), fmt, &tm);
  return buf;
}

std::string RandomHex8() {
  static thread_local std::mt19937_64 rng{std::random_device{}() ^
                                          (static_cast<std::uint64_t>(std::random_device{}()) << 32)};
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%08x", static_cast<unsigned>(rng() & 0xffffffffu));
  return buf;
}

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

}  // namespace

fs::path JobsDir() { return paths::home() / "jobs"; }
fs::path JobDir(const std::string& id) { return JobsDir() / id; }
fs::path JobFile(const std::string& id) { return JobDir(id) / "job.json"; }

std::string NewJobId(std::chrono::system_clock::time_point now) {
  return FormatUtc(now, "%Y%m%dT%H%M%SZ") + "-" + RandomHex8();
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
  fs::rename(tmp, path, ec);  // replaces an existing file on POSIX and Windows
  if (ec) {
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

bool CreateJob(Job& job) {
  std::error_code ec;
  fs::create_directories(JobsDir(), ec);
  if (ec) return false;
  const auto now = std::chrono::system_clock::now();
  for (int attempt = 0; attempt < 16; ++attempt) {
    const std::string id = NewJobId(now);
    ec.clear();
    // create_directory reports false (no error) when it already exists.
    if (fs::create_directory(JobDir(id), ec) && !ec) {
      job.id = id;
      job.created = FormatUtc(now, "%Y-%m-%dT%H:%M:%SZ");
      if (SaveJob(job)) return true;
      fs::remove_all(JobDir(id), ec);
      return false;
    }
    if (ec) return false;
  }
  return false;
}

bool SaveJob(const Job& job) {
  if (job.id.empty()) return false;
  return WriteFileAtomic(JobFile(job.id), ToJson(job));
}

std::optional<Job> LoadJob(const std::string& id) {
  std::ifstream in(JobFile(id), std::ios::binary);
  if (!in) return std::nullopt;
  std::ostringstream buf;
  buf << in.rdbuf();
  return FromJson(buf.str());
}

std::vector<std::string> ListJobIds() {
  std::vector<std::string> ids;
  std::error_code ec;
  for (fs::directory_iterator it(JobsDir(), ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code fec;
    if (it->is_directory(fec) && fs::exists(it->path() / "job.json", fec)) {
      ids.push_back(it->path().filename().string());
    }
  }
  std::sort(ids.begin(), ids.end());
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
  std::error_code ec;
  fs::create_directories(JobDir(id), ec);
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

bool UpdateJob(const std::string& id, const std::function<bool(Job&)>& edit) {
  static std::mutex job_mutex;
  std::lock_guard<std::mutex> guard(job_mutex);
  auto job = LoadJob(id);
  if (!job) return false;
  if (!edit(*job)) return false;
  return SaveJob(*job);
}

}  // namespace tinto::jobs

#include "tinto/job_update.hpp"

#include <filesystem>
#include <mutex>

#include "tinto/job_store.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace tinto::jobs {

namespace {

// Exclusive cross-process lock on <job>/job.lock, held for one read-modify-write.
// Stage workers are separate processes (D13); without it two of them could load
// the same job.json, and the later save would drop the earlier one's fields (or
// collide on the shared temp file).
class JobFileLock {
 public:
  explicit JobFileLock(const std::string& id) {
    std::error_code ec;
    std::filesystem::create_directories(JobDir(id), ec);
    const auto path = JobDir(id) / "job.lock";
#ifdef _WIN32
    handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle_ != INVALID_HANDLE_VALUE) {
      OVERLAPPED ov{};
      locked_ = LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &ov) != 0;
    }
#else
    fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd_ >= 0) locked_ = ::flock(fd_, LOCK_EX) == 0;
#endif
  }

  ~JobFileLock() {
#ifdef _WIN32
    if (handle_ != INVALID_HANDLE_VALUE) {
      if (locked_) {
        OVERLAPPED ov{};
        UnlockFileEx(handle_, 0, 1, 0, &ov);
      }
      CloseHandle(handle_);
    }
#else
    if (fd_ >= 0) {
      if (locked_) ::flock(fd_, LOCK_UN);
      ::close(fd_);
    }
#endif
  }

  JobFileLock(const JobFileLock&) = delete;
  JobFileLock& operator=(const JobFileLock&) = delete;
  bool locked() const { return locked_; }

 private:
  bool locked_ = false;
#ifdef _WIN32
  HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
  int fd_ = -1;
#endif
};

}  // namespace

bool UpdateJob(const std::string& id, const std::function<bool(Job&)>& edit) {
  static std::mutex mutex;
  std::lock_guard<std::mutex> guard(mutex);
  JobFileLock file_lock(id);
  if (!file_lock.locked()) return false;
  auto job = LoadJob(id);
  if (!job) return false;
  if (!edit(*job)) return false;
  return SaveJob(*job);
}

}  // namespace tinto::jobs

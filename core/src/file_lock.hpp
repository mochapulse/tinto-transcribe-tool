#pragma once

#include <filesystem>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <cerrno>
#include <unistd.h>
#endif

namespace tinto {

class FileLock {
 public:
  // Without `wait` a lock held elsewhere is not acquired; see locked().
  explicit FileLock(const std::filesystem::path& path, bool wait = true) {
#ifdef _WIN32
    handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle_ != INVALID_HANDLE_VALUE) {
      OVERLAPPED ov{};
      const DWORD flags = LOCKFILE_EXCLUSIVE_LOCK | (wait ? 0 : LOCKFILE_FAIL_IMMEDIATELY);
      locked_ = LockFileEx(handle_, flags, 0, 1, 0, &ov) != 0;
    }
#else
    fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd_ < 0) return;
    int status = 0;
    // A stop request (a signal without SA_RESTART) interrupts the wait; it is not a failure.
    do { status = ::flock(fd_, wait ? LOCK_EX : LOCK_EX | LOCK_NB); } while (status != 0 && errno == EINTR);
    locked_ = status == 0;
#endif
  }

  ~FileLock() {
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

  FileLock(const FileLock&) = delete;
  FileLock& operator=(const FileLock&) = delete;
  bool locked() const { return locked_; }

 private:
  bool locked_ = false;
#ifdef _WIN32
  HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
  int fd_ = -1;
#endif
};

}  // namespace tinto

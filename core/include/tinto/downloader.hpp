#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

// Resumable, integrity-checked downloads into ~/.tinto/models/ (plan D9, T21).
// The network is behind IDownloader so tests can script it.
namespace tinto {

class IDownloader {
 public:
  virtual ~IDownloader() = default;

  // True when a transfer tool is usable on this machine.
  virtual bool Available() const = 0;

  // Transfers `url` into `file`. When `file` already holds a prefix of the content,
  // continues after it (HTTP range). Returns false on any failure and leaves the
  // bytes received so far in `file` so the next call can resume.
  virtual bool Fetch(const std::string& url, const std::filesystem::path& file) = 0;
};

// Production downloader: the same curl mechanism as `tinto init` (HTTPS only).
std::unique_ptr<IDownloader> MakeCurlDownloader();

struct DownloadSpec {
  std::string name;  // for messages
  std::string url;
  std::uintmax_t bytes = 0;  // 0: size unknown, only the sha256 is checked
  std::string sha256;  // 64 lowercase hex characters
};

enum class FetchStatus {
  kDownloaded,       // fetched, verified and published
  kAlreadyPresent,   // a valid file was already in place; nothing was transferred
  kUnavailable,      // no transfer tool
  kNetworkError,     // transfer failed; the partial file is kept for resume
  kIntegrityError,   // size or sha256 mismatch; nothing was published
  kFilesystemError,  // staging or publishing failed
};

struct FetchResult {
  FetchStatus status = FetchStatus::kNetworkError;
  std::uintmax_t resumed_from = 0;  // bytes already staged when the transfer started
  std::string message;
  bool ok() const {
    return status == FetchStatus::kDownloaded || status == FetchStatus::kAlreadyPresent;
  }
};

// Ensures `destination` holds the content described by `spec`. A valid file is left
// alone. Otherwise the content goes to "<destination>.part" (a partial file from an
// earlier attempt is resumed), is checked against size and sha256, and only then
// renamed to `destination`. A file that fails the check is deleted and never published.
FetchResult FetchVerified(IDownloader& downloader, const DownloadSpec& spec,
                          const std::filesystem::path& destination);

}  // namespace tinto

#include "tinto/downloader.hpp"

#include <system_error>

#include "tinto/model_install.hpp"

namespace tinto {
namespace {

namespace fs = std::filesystem;

class CurlDownloader : public IDownloader {
 public:
  bool Available() const override { return ModelDownloaderAvailable(); }
  bool Fetch(const std::string& url, const fs::path& file) override {
    return CurlFetch(url, file, true);
  }
};

// Size is checked only when the spec knows it (bytes > 0); the sha256 always is.
bool Matches(const fs::path& file, const DownloadSpec& spec) {
  std::error_code error;
  if (!fs::is_regular_file(file, error)) return false;
  if (spec.bytes > 0 && fs::file_size(file, error) != spec.bytes) return false;
  return !error && Sha256OfFile(file) == spec.sha256;
}

FetchResult Result(FetchStatus status, std::string message, std::uintmax_t resumed_from = 0) {
  FetchResult result;
  result.status = status;
  result.message = std::move(message);
  result.resumed_from = resumed_from;
  return result;
}

}  // namespace

std::unique_ptr<IDownloader> MakeCurlDownloader() { return std::make_unique<CurlDownloader>(); }

FetchResult FetchVerified(IDownloader& downloader, const DownloadSpec& spec,
                          const fs::path& destination) {
  if (Matches(destination, spec)) {
    return Result(FetchStatus::kAlreadyPresent, spec.name + " is already present");
  }
  if (!downloader.Available()) {
    return Result(FetchStatus::kUnavailable, "curl is required to download " + spec.name);
  }

  std::error_code error;
  fs::create_directories(destination.parent_path(), error);
  if (error) return Result(FetchStatus::kFilesystemError, "cannot create " + destination.parent_path().string());
  const fs::path staging = fs::path(destination).concat(".part");

  std::uintmax_t staged = 0;
  if (fs::is_regular_file(staging, error)) {
    staged = fs::file_size(staging, error);
    if (error || (spec.bytes > 0 && staged > spec.bytes)) {  // unusable prefix: start over
      fs::remove(staging, error);
      staged = 0;
    }
  }
  const bool complete = staged > 0 && Matches(staging, spec);
  if (!complete && spec.bytes > 0 && staged == spec.bytes) {
    fs::remove(staging, error);
    if (error) return Result(FetchStatus::kFilesystemError, "cannot reset " + spec.name);
    staged = 0;
  }
  // A complete staged file needs no transfer (a range request past the end fails).
  if (!complete && !downloader.Fetch(spec.url, staging)) {
    return Result(FetchStatus::kNetworkError, "download failed: " + spec.name, staged);
  }
  if (!Matches(staging, spec)) {
    fs::remove(staging, error);
    return Result(FetchStatus::kIntegrityError,
                  "integrity check failed (size or sha256): " + spec.name, staged);
  }
  fs::rename(staging, destination, error);
  if (error) {
    return Result(FetchStatus::kFilesystemError, "cannot publish " + destination.string(), staged);
  }
  return Result(FetchStatus::kDownloaded, "downloaded " + spec.name, staged);
}

}  // namespace tinto

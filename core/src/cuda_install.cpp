#include "tinto/cuda_install.hpp"

#include <ostream>
#include <system_error>

#include "tinto/model_install.hpp"

namespace tinto {
namespace {

namespace fs = std::filesystem;

bool Matches(const fs::path& file, const CudaFile& expected) {
  std::error_code error;
  return fs::is_regular_file(fs::symlink_status(file, error)) &&
         fs::file_size(file, error) == expected.bytes && !error &&
         Sha256OfFile(file) == expected.sha256;
}

std::string Download(IDownloader& downloader, const DownloadSpec& spec, const fs::path& folder,
                     std::ostream* log) {
  if (log) *log << "Downloading CUDA file " << spec.name << " (" << spec.bytes / (1024 * 1024)
                << " MiB)" << std::endl;
  const auto result = FetchVerified(downloader, spec, folder / spec.name);
  return result.ok() ? std::string{} : result.message;
}

// Fills `staging` with the pinned files; `scratch` receives the raw archive members.
std::string Stage(const CudaPin& pin, const fs::path& downloads, const fs::path& scratch,
                  const fs::path& staging, std::ostream* log) {
  for (const auto& archive : pin.archives) {
    if (log) *log << "Extracting " << archive.download.name << std::endl;
    std::vector<std::string> members;
    for (const auto& member : archive.members) members.push_back(member.path);
    fs::remove_all(scratch);
    fs::create_directories(scratch);
    if (!ExtractArchiveMembers(downloads / archive.download.name, members, scratch))
      return "could not extract " + archive.download.name + " (tar is required, with xz on Linux)";
    for (const auto& member : archive.members) {
      // The extraction drops the archive root directory.
      const auto source = scratch / fs::u8path(member.path.substr(member.path.find('/') + 1));
      if (!Matches(source, member.file))
        return "integrity check failed (size or sha256): " + member.file.name;
      fs::rename(source, staging / member.file.name);
    }
  }
  for (const auto& download : pin.downloads) {
    const auto source = downloads / download.name;
    const auto target = staging / download.name;
    // A link keeps the verified download for a retry without a second copy on disk.
    std::error_code error;
    fs::create_hard_link(source, target, error);
    if (error) fs::copy_file(source, target);
  }
  return {};
}

}  // namespace

std::uint64_t CudaDownloadBytes(const CudaPin& pin) {
  std::uint64_t total = 0;
  for (const auto& download : pin.downloads) total += download.bytes;
  for (const auto& archive : pin.archives) total += archive.download.bytes;
  return total;
}

std::string InstallCudaFiles(const CudaPin& pin, IDownloader& downloader, const fs::path& root,
                             const std::function<bool(const fs::path&)>& loads,
                             std::ostream* log) {
  const auto downloads = root / "download";
  const auto scratch = root / "extract";
  const auto staging = root / "staging";
  std::string failure;
  try {
    for (const auto& download : pin.downloads) {
      failure = Download(downloader, download, downloads, log);
      if (!failure.empty()) return failure;
    }
    for (const auto& archive : pin.archives) {
      failure = Download(downloader, archive.download, downloads, log);
      if (!failure.empty()) return failure;
    }
    fs::remove_all(staging);
    fs::create_directories(staging);
    failure = Stage(pin, downloads, scratch, staging, log);
    if (failure.empty() && !loads(staging))
      failure = "Downloaded CUDA backend could not initialize. CPU remains available";
    if (failure.empty()) fs::rename(staging, root / "active");
  } catch (const std::exception& error) {
    failure = error.what();
  }
  std::error_code ignored;
  fs::remove_all(scratch, ignored);
  fs::remove_all(staging, ignored);
  if (failure.empty()) fs::remove_all(downloads, ignored);
  return failure;
}

}  // namespace tinto

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

#include "tinto/downloader.hpp"

// Download, verification and activation of the CUDA add-on files. The pin is a parameter so
// tests can install fixtures; the product only uses PinnedCuda().
namespace tinto {

struct CudaFile {
  std::string name;  // file name inside the add-on directory
  std::uint64_t bytes = 0;
  std::string sha256;
};

struct CudaArchiveMember {
  std::string path;  // "<archive root>/<...>" as stored in the archive; a regular file
  CudaFile file;
};

struct CudaArchive {
  DownloadSpec download;  // the archive; download.name is its file name
  std::vector<CudaArchiveMember> members;
};

struct CudaPin {
  std::string id;  // $TINTO_HOME/cuda/<id>; changes whenever any pinned file changes
  std::vector<DownloadSpec> downloads;  // used as downloaded, under download.name
  std::vector<CudaArchive> archives;
};

// The add-on pinned in this source for this platform (cuda_pin.cpp).
const CudaPin& PinnedCuda();

// Bytes transferred by a fresh installation.
std::uint64_t CudaDownloadBytes(const CudaPin& pin);

// Downloads, verifies and extracts the pin into "<root>/staging", and renames it to
// "<root>/active" once `loads` accepts it. Returns an error message, or an empty string.
// "<root>/active" is never created or changed by a failed call. Verified or partial
// downloads stay in "<root>/download" for a retry. The caller holds the install lock.
std::string InstallCudaFiles(const CudaPin& pin, IDownloader& downloader,
                             const std::filesystem::path& root,
                             const std::function<bool(const std::filesystem::path&)>& loads,
                             std::ostream* log);

}  // namespace tinto

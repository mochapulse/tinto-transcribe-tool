#pragma once

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>

#include "tinto/whisper_info.hpp"

namespace tinto {

class IDownloader;

struct CudaAddonStatus {
  CudaProbeResult backend;
  bool compatible = false;
  bool installed = false;
  std::string compatibility;
  std::uint64_t download_bytes = 0;
};

std::filesystem::path CudaAddonDirectory();
CudaAddonStatus InspectCudaAddon(bool check_hardware, bool check_download = false);
std::string InstallCudaAddon(IDownloader& downloader, std::ostream* log,
                             std::uint64_t expected_bytes);

}  // namespace tinto

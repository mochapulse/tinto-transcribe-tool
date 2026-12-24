#include "tinto/cuda_addon.hpp"

#include <mutex>

#include "file_lock.hpp"
#include "tinto/cuda_install.hpp"
#include "tinto/paths.hpp"

namespace tinto {
namespace {

namespace fs = std::filesystem;

#ifdef _WIN32
constexpr const char* kPlatform = "windows-x86_64";
constexpr const char* kBackend = "ggml-cuda.dll";
#else
constexpr const char* kPlatform = "linux-x86_64";
constexpr const char* kBackend = "libggml-cuda.so";
#endif
#if defined(TINTO_GGML_BACKEND_DL) && (defined(_M_X64) || defined(__x86_64__))
constexpr bool kSupportedBuild = true;
#else
constexpr bool kSupportedBuild = false;
#endif

std::mutex install_mutex;

fs::path AddonRoot() {
  return fs::absolute(paths::home() / "cuda" / PinnedCuda().id / kPlatform);
}

std::string DriverMessage(CudaDriverStatus status) {
  switch (status) {
    case CudaDriverStatus::kCompatible: return "Compatible NVIDIA GPU and driver";
    case CudaDriverStatus::kNoDriver: return "NVIDIA CUDA driver not found";
    case CudaDriverStatus::kNoDevice: return "No NVIDIA CUDA device detected";
    case CudaDriverStatus::kOldDriver: return "NVIDIA driver does not support CUDA 13";
    case CudaDriverStatus::kUnsupportedDevice: return "NVIDIA GPU is outside the supported CUDA architectures";
    case CudaDriverStatus::kUnavailable: return "Could not initialize the NVIDIA driver or check the device";
  }
  return "CUDA hardware check unavailable";
}

}  // namespace

fs::path CudaAddonDirectory() {
  if (!kSupportedBuild) return {};
  std::error_code error;
  const auto root = fs::absolute(paths::home() / "cuda" / PinnedCuda().id / kPlatform, error);
  if (error) return {};
  const auto active = root / "active";
  return fs::is_regular_file(active / kBackend, error) ? active : fs::path{};
}

CudaAddonStatus InspectCudaAddon(bool check_hardware, bool check_download) {
  CudaAddonStatus result;
  const auto installed = CudaAddonDirectory();
  result.installed = !installed.empty();
  result.backend = ProbeWhisperCudaIsolated(installed);
  if (!result.backend.available && result.installed) {
    result.backend = ProbeWhisperCudaIsolated();
  }
  if (!check_hardware) return result;
  if (!kSupportedBuild) {
    result.compatibility = "This build does not support the CUDA add-on";
    return result;
  }
  const auto driver = ProbeCudaDriverIsolated();
  result.compatible = driver == CudaDriverStatus::kCompatible;
  result.compatibility = DriverMessage(driver);
  if (check_download && !result.backend.available && result.compatible && !result.installed)
    result.download_bytes = CudaDownloadBytes(PinnedCuda());
  return result;
}

std::string InstallCudaAddon(IDownloader& downloader, std::ostream* log,
                             std::uint64_t expected_bytes) {
  if (!kSupportedBuild) return "This build does not support the CUDA add-on";
  const auto driver = ProbeCudaDriverIsolated();
  if (driver != CudaDriverStatus::kCompatible) return DriverMessage(driver);

  try {
    std::lock_guard<std::mutex> guard(install_mutex);
    const auto root = AddonRoot();
    fs::create_directories(root);
    const FileLock lock(root / "install.lock");
    if (!lock.locked()) return "could not lock the CUDA add-on directory";
    const auto active = root / "active";
    if (fs::exists(active)) {
      if (ProbeWhisperCudaIsolated(active).available) return {};
      return "Installed CUDA add-on could not initialize. Close tinto and remove " +
             active.u8string() + " before retrying";
    }
    if (ProbeWhisperCudaIsolated().available) return {};

    if (expected_bytes && CudaDownloadBytes(PinnedCuda()) != expected_bytes)
      return "CUDA download size changed. Reopen tinto init to review it";
    return InstallCudaFiles(PinnedCuda(), downloader, root, [](const fs::path& directory) {
      return ProbeWhisperCudaIsolated(directory).available;
    }, log);
  } catch (const std::exception& error) {
    return error.what();
  }
}

}  // namespace tinto

#include "tinto/cuda_addon.hpp"

#include <array>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <vector>

#include "file_lock.hpp"
#include "json.hpp"
#include "tinto/downloader.hpp"
#include "tinto/model_install.hpp"
#include "tinto/paths.hpp"
#include "tinto/version.hpp"

namespace tinto {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

#ifdef _WIN32
constexpr const char* kPlatform = "windows-x86_64";
constexpr std::array kFiles = {"ggml-cuda.dll", "cudart64_13.dll", "cublas64_13.dll",
                              "cublasLt64_13.dll", "NVIDIA-CUDA-RUNTIME-LICENSE.txt",
                              "NVIDIA-CUBLAS-LICENSE.txt"};
#else
constexpr const char* kPlatform = "linux-x86_64";
constexpr std::array kFiles = {"libggml-cuda.so", "libcudart.so.13", "libcublas.so.13",
                              "libcublasLt.so.13", "NVIDIA-CUDA-RUNTIME-LICENSE.txt",
                              "NVIDIA-CUBLAS-LICENSE.txt"};
#endif
#if defined(TINTO_GGML_BACKEND_DL) && (defined(_M_X64) || defined(__x86_64__))
constexpr bool kSupportedBuild = true;
#else
constexpr bool kSupportedBuild = false;
#endif
constexpr std::uint64_t kManifestLimit = 8192;
constexpr std::uint64_t kMaxFileBytes = 1ULL << 30;

std::mutex install_mutex;

fs::path AddonRoot() {
  return fs::absolute(paths::home() / "cuda" / kVersion / kPlatform);
}

std::string AssetBase() {
  return std::string("https://github.com/mochapulse/tinto-transcribe-tool/releases/download/cuda-v") +
         kVersion + "/tinto-cuda-" + kPlatform + "-";
}

struct Manifest {
  std::uint64_t bytes = 0;
  std::vector<DownloadSpec> files;
};

Manifest ReadManifest(const fs::path& manifest) {
  const auto size = fs::file_size(manifest);
  if (size == 0 || size > kManifestLimit) throw std::runtime_error("invalid CUDA manifest size");
  std::ifstream input(manifest, std::ios::binary);
  const auto doc = json::parse(input);
  if (doc.at("version") != kVersion || doc.at("platform") != kPlatform ||
      doc.at("cuda") != "13.1" || !doc.at("files").is_object() ||
      doc.at("files").size() != kFiles.size()) {
    throw std::runtime_error("CUDA manifest is for a different build");
  }
  Manifest result;
  for (const char* name : kFiles) {
    const auto& file = doc.at("files").at(name);
    const auto& size_field = file.at("bytes");
    const auto bytes = size_field.get<std::uint64_t>();
    const auto digest = file.at("sha256").get<std::string>();
    if (!size_field.is_number_unsigned() || !bytes || bytes > kMaxFileBytes ||
        digest.size() != 64 || digest.find_first_not_of("0123456789abcdef") != std::string::npos) {
      throw std::runtime_error("invalid CUDA manifest file entry");
    }
    result.files.push_back({name, AssetBase() + name, bytes, digest});
    result.bytes += bytes;
  }
  return result;
}

Manifest FetchManifest(const fs::path& root) {
  const auto path = root / "manifest.json";
  if (!CurlFetch(AssetBase() + "manifest.json", path, false, kManifestLimit))
    throw std::runtime_error("CUDA download is unavailable for this version and platform");
  return ReadManifest(path);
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
  const auto root = fs::absolute(paths::home() / "cuda" / kVersion / kPlatform, error);
  if (error) return {};
  const auto active = root / "active";
  return fs::is_regular_file(active / kFiles.front(), error) ? active : fs::path{};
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
  if (!check_download || result.backend.available || !result.compatible || result.installed) return result;

  try {
    std::lock_guard<std::mutex> guard(install_mutex);
    const auto root = AddonRoot();
    fs::create_directories(root);
    const FileLock lock(root / "install.lock");
    if (!lock.locked()) throw std::runtime_error("could not lock the CUDA add-on directory");
    result.download_bytes = FetchManifest(root).bytes;
  } catch (const std::exception& error) {
    result.compatibility += std::string(". ") + error.what();
  }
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

    const auto manifest = FetchManifest(root);
    if (expected_bytes && manifest.bytes != expected_bytes)
      return "CUDA download size changed. Reopen tinto init to review it";
    const auto staging = root / "download";
    for (const auto& file : manifest.files) {
      if (log) *log << "Checking CUDA file " << file.name << std::endl;
      const auto result = FetchVerified(downloader, file, staging / file.name);
      if (!result.ok()) return result.message;
    }

    if (!ProbeWhisperCudaIsolated(staging).available) {
      return "Downloaded CUDA backend could not initialize. CPU remains available";
    }
    fs::rename(staging, active);
    return {};
  } catch (const std::exception& error) {
    return error.what();
  }
}

}  // namespace tinto

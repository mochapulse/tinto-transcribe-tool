#pragma once

#include <filesystem>
#include <string>

namespace tinto {

// Returns whisper.cpp's build information, or an empty string in a build without Whisper.
std::string WhisperBuildInfo();
void LoadWhisperCpuBackend();
void LoadWhisperBackends();
void LoadWhisperBackendsForProbe(const std::filesystem::path& directory);

struct CudaProbeResult {
  bool available = false;
  std::string reason;
};

enum class CudaDriverStatus {
  kCompatible = 0,
  kNoDriver = 2,
  kNoDevice = 3,
  kOldDriver = 4,
  kUnsupportedDevice = 5,
  kUnavailable = 6,
};

CudaProbeResult ProbeWhisperCudaIsolated(const std::filesystem::path& directory = {});
CudaDriverStatus ProbeCudaDriverIsolated();

// Called by the isolated helper.
bool ProbeWhisperCudaInProcess(const std::filesystem::path& directory = {});
CudaDriverStatus ProbeCudaDriverInProcess();

}  // namespace tinto

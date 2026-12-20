#pragma once

#include <optional>
#include <string>

namespace tinto {

// Machine profile written by `tinto init` to ~/.tinto/profile.json.
// Precedence at runtime: CLI flag > machine profile > built-in default.
// Field names mirror examples/hardware-profiler/arch-09-profile.sh.
struct Profile {
  // hardware
  std::string os;
  std::string distro;
  std::string cpu;
  int cores_physical = 0;
  int threads_logical = 0;
  int ram_gb = 0;
  int vram_mb = 0;  // total VRAM of the largest NVIDIA GPU (nvidia-smi); 0 when none
  bool avx2 = false;
  std::string gpu;
  std::string accel;  // "cuda", "rocm" or "cpu"
  bool gpu_backend_available = false;  // Runtime-verified capability; never persisted.

  // chosen defaults (plan D9: one model per stage, no live/batch split)
  std::string transcription_model;  // identifier, e.g. "large-v3-turbo-q5_0"
  std::string diarization_model;
  std::string decision_source;      // "bench-table" or "built-in default table"
  int threads_batch = 1;
  std::string lang = "es";
  std::string backend = "local";
};

// Default inference threads: reserve ceil(20%) of physical cores, with one thread minimum.
// On one core the reserve cannot be guaranteed; other processes can still use the core.
int DefaultInferenceThreads(int physical_cores);

// Detects hardware on the current platform and decides the default parameters:
// the measured pick from the bench table when one is available (see
// bench_table.hpp), else the built-in default table.
Profile DetectAndDecide();

// Writes the profile to paths::profile(), creating the ~/.tinto layout first.
// Throws std::runtime_error if the file cannot be written.
void WriteProfile(const Profile& profile);

// Reads the profile back; std::nullopt if it is missing or does not match the current
// format (see ProfileProblem). There is no support for older files and no migration.
std::optional<Profile> ReadProfile();

// Empty when the profile is missing (init has not run) or valid. Otherwise an
// "ERROR: ..." sentence that names the profile file and the offending key (or the
// parse failure) and says how to fix it. tinto never rewrites or migrates a profile.
std::string ProfileProblem();

}  // namespace tinto

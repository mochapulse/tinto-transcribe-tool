#pragma once

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

namespace tinto {

struct ModelAsset {
  const char* name;
  const char* url;
  std::uintmax_t bytes;
  const char* sha256;
};

enum class ModelState { kReady, kMissing, kWrongSize, kWrongHash, kUnreadable };

std::vector<ModelAsset> RequiredModels();
ModelState InspectModel(const std::filesystem::path& file, const ModelAsset& asset,
                        bool verify_hash);
const char* ToString(ModelState state);
bool ModelDownloaderAvailable();

// Building blocks shared with the resumable downloader (downloader.hpp).
// SHA-256 of a file as 64 lowercase hex characters; empty when it cannot be read.
std::string Sha256OfFile(const std::filesystem::path& file);
// HTTPS-only transfer of `url` into `file` with curl; `resume` continues after the bytes
// already in `file` (HTTP range). Returns false on any failure.
bool CurlFetch(const std::string& url, const std::filesystem::path& file, bool resume, std::uintmax_t max_bytes = 0);

// Extracts the named regular-file members of a .zip or .tar.xz archive into the existing
// directory `destination` with the system tar, dropping each member's first path component.
// Only the named members are written. The caller passes a hash-verified archive and checks
// the extracted files. Returns false on any failure.
bool ExtractArchiveMembers(const std::filesystem::path& archive,
                           const std::vector<std::string>& members,
                           const std::filesystem::path& destination);

// Populate the model cache for the features compiled into this binary.
// Downloads only absent or invalid files and never publishes a partial file.
void InstallModels(std::ostream& progress);

// Same, for the models every build needs whatever the transcription pick is (the Silero VAD
// and the diarization models). The transcription model comes from calibration.
void InstallSupportModels(std::ostream& progress);

}  // namespace tinto

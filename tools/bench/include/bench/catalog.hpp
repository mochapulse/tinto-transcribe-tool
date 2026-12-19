#pragma once
// Candidate catalog (eligibility per plan D10/Q9) and weights-manifest verification (D12).

#include <string>
#include <vector>

namespace tinto::bench {

struct CatalogEntry {
  std::string id;           // stable id, e.g. "whisper.cpp/ggml-small-q5_1"
  std::string task;         // "transcribe" or "diarize"
  std::string runtime;      // "whisper.cpp", "sherpa-onnx", "nemo", ...
  std::string weights;      // path relative to the weights directory (~/tinto-weights)
  bool eligible = false;    // false = `not-eligible`: listed, never run, never silently dropped
  std::string reason;       // mandatory for not-eligible entries
};

// Parses the tab-separated catalog: `id task runtime weights eligibility reason`, one entry per
// line; blank lines and lines starting with '#' are skipped. A header line starting with `id`
// is skipped. Returns false and sets `error` (with the 1-based line number) on a malformed line.
bool ParseCatalog(const std::string& text, std::vector<CatalogEntry>* entries, std::string* error);

enum class ManifestStatus {
  kVerified,        // the file is listed in the manifest and the hash matches
  kMismatch,        // listed, but the hash differs
  kNotInManifest,   // a manifest was found but does not list this file
  kNoManifest,      // no MANIFEST.json above the file: nothing to check against
};
const char* ManifestStatusName(ManifestStatus status);

// Looks `file_name` up in a ~/tinto-weights style MANIFEST.json (repository -> files -> name ->
// sha256) and compares with `actual_sha256`. `expected` receives the manifest hash when listed.
ManifestStatus CheckManifestJson(const std::string& manifest_json, const std::string& file_name,
                                 const std::string& actual_sha256, std::string* expected);

// Walks up from `model_file` looking for MANIFEST.json (at most 3 levels) and applies
// CheckManifestJson. `actual_sha256` is the already computed hash of the file.
ManifestStatus CheckManifestForFile(const std::string& model_file, const std::string& actual_sha256,
                                    std::string* expected);

// "ggml-small-q5_1.bin" -> "whisper.cpp/ggml-small-q5_1".
std::string WhisperModelId(const std::string& model_file);

// True when a whisper.cpp system info string names a compiled-in GPU backend.
bool GpuBackendInSystemInfo(const std::string& system_info);

}  // namespace tinto::bench

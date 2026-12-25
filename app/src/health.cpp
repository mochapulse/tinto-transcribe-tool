// health and doctor: what this machine has and what it still needs.
#include <algorithm>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "internal.hpp"
#include "tinto/app/app.hpp"
#include "tinto/bench_table.hpp"
#include "tinto/calibrate.hpp"
#include "tinto/capture_factory.hpp"
#include "tinto/daemon.hpp"
#include "tinto/model_install.hpp"
#include "tinto/paths.hpp"
#include "tinto/profile.hpp"

namespace tinto::app {

namespace {

struct Required {
  std::string name;
  std::uintmax_t bytes = 0;
  std::string sha256;
  bool verifiable = true;   // size and sha256 known
  bool pending_ok = false;  // absent is "pending", not a failure
};

bool IsAsr(const tinto::ModelAsset& asset) {
  const std::string name = asset.name;
  return name.rfind("ggml-", 0) == 0 && name.find("silero") == std::string::npos;
}

// The files this machine needs: with a profile, the VAD, the diarization models and the
// profile's chosen transcription model (absent is "pending"); without one, every model.
std::vector<Required> RequiredFor(const std::optional<tinto::Profile>& profile) {
  std::vector<Required> out;
  const auto all = tinto::RequiredModels();
  for (const auto& asset : all) {
    if (profile && IsAsr(asset)) continue;
    // An int8 segmentation model from an older version still diarizes until the new
    // one is downloaded.
    std::error_code ec;
    const bool covered = std::string_view(asset.name) == "diarization/segmentation.onnx" &&
                         std::filesystem::is_regular_file(
                             tinto::paths::models_dir() / "diarization/segmentation.int8.onnx", ec);
    out.push_back({asset.name, asset.bytes, asset.sha256, true, covered});
  }
  if (!profile || profile->transcription_model.empty()) return out;
  const bool whisper = std::any_of(all.begin(), all.end(), IsAsr);
  if (!whisper) return out;

  Required asr;
  asr.name = tinto::AsrModelFileName(profile->transcription_model);
  asr.pending_ok = true;
  const auto known = std::find_if(all.begin(), all.end(), [&](const auto& a) { return asr.name == a.name; });
  if (known != all.end()) {
    asr.bytes = known->bytes;
    asr.sha256 = known->sha256;
  } else {
    asr.verifiable = false;
    tinto::BenchTable table;
    std::string error;
    const auto path = tinto::FindBenchTablePath();
    if (!path.empty() && tinto::LoadBenchTable(path, table, error)) {
      for (const auto& c : table.candidates) {
        if (c.eligible && c.id == profile->transcription_model &&
            c.kind == tinto::CandidateKind::kTranscription) {
          asr.sha256 = c.sha256;
          asr.bytes = static_cast<std::uintmax_t>(c.file_size_bytes);
          asr.verifiable = true;
        }
      }
    }
  }
  out.push_back(std::move(asr));
  return out;
}

}  // namespace

HealthResult App::Health(const HealthRequest& request) {
  HealthResult result;
  const bool detailed = request.detailed;
  const char* command = detailed ? "doctor" : "health";
  try {
    if (const auto gate = internal::ProfileGate(command); !gate.ok()) {
      result.outcome = gate;
      return result;
    }
    if (services_.cuda_probe) result.cuda = services_.cuda_probe();
    const auto profile = tinto::ReadProfile();
    const auto assets = RequiredFor(profile);
    result.version = Version();
    result.data_dir = tinto::paths::home().string();
    result.profile_path = tinto::paths::profile().string();
    result.has_profile = profile.has_value();
    if (profile) {
      result.os = profile->os;
      result.distro = profile->distro;
      result.cores_physical = profile->cores_physical;
      result.ram_gb = profile->ram_gb;
    }
    result.downloader_available = tinto::ModelDownloaderAvailable();
#ifdef TINTO_WITH_WHISPER
    result.transcription_built_in = true;
#endif
#ifdef TINTO_WITH_DIARIZATION
    result.diarization_built_in = true;
#endif
    result.models_total = assets.size();
    for (const auto& asset : assets) {
      const auto file = tinto::paths::models_dir() / asset.name;
      AssetStatus status;
      status.name = asset.name;
      if (asset.verifiable) {
        const tinto::ModelAsset check{asset.name.c_str(), "", asset.bytes, asset.sha256.c_str()};
        const auto state = tinto::InspectModel(file, check, detailed);
        if (state == tinto::ModelState::kReady) ++result.models_ready;
        else if (state == tinto::ModelState::kMissing && asset.pending_ok) ++result.models_pending;
        status.label = state == tinto::ModelState::kMissing && asset.pending_ok
                           ? (asset.name.rfind("diarization/", 0) == 0 ? "model pending (run tinto init)"
                                                                      : "model pending (run tinto calibrate)")
                           : tinto::ToString(state);
        status.shown = !(state == tinto::ModelState::kReady && !detailed);
      } else {  // a pick the bench table cannot describe: presence is all that can be checked
        std::error_code ec;
        const bool present = std::filesystem::is_regular_file(file, ec);
        if (present) ++result.models_ready;
        else ++result.models_pending;
        status.label = present ? "ready (not verifiable)" : "model pending (run tinto calibrate)";
      }
      result.assets.push_back(std::move(status));
    }
    const auto capture = tinto::ProbeCapture();
    result.audio = {capture.enumerated, capture.backend, capture.inputs, capture.outputs};
    result.worker_running = tinto::IsProcessAlive(tinto::ReadPid());
    result.ready = profile.has_value() &&
                   result.models_ready + result.models_pending == assets.size();
    if (!result.ready) result.outcome = Failure("");
  } catch (const std::exception& error) {
    result.outcome = Failure(std::string(command) + ": " + error.what());
  }
  return result;
}

}  // namespace tinto::app

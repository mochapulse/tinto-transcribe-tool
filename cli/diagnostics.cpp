#include "diagnostics.hpp"

#include <exception>
#include <iostream>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "tinto/bench_table.hpp"
#include "tinto/calibrate.hpp"
#include "tinto/capture_factory.hpp"
#include "tinto/daemon.hpp"
#include "tinto/model_install.hpp"
#include "tinto/paths.hpp"
#include "tinto/profile.hpp"
#include "tinto/version.hpp"

namespace {

struct Required {
  std::string name;
  std::uintmax_t bytes = 0;
  std::string sha256;
  bool verifiable = true;   // size and sha256 known
  bool pending_ok = false;  // absent is "pending", not a failure (the profile's ASR model)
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
    out.push_back({asset.name, asset.bytes, asset.sha256, true, false});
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

int CmdDiagnostics(bool detailed) {
  const char* command = detailed ? "doctor" : "health";
  try {
    const auto profile = tinto::ReadProfile();
    const auto assets = RequiredFor(profile);
    std::size_t ready = 0;
    std::size_t pending = 0;
    if (detailed) {
      std::cout << "tinto " << tinto::kVersion << "\n"
                << "  data directory: " << tinto::paths::home() << "\n"
                << "  profile: " << tinto::paths::profile() << "\n";
      if (profile) {
        std::cout << "  system: " << profile->os << " / " << profile->distro
                  << ", " << profile->cores_physical << " cores, " << profile->ram_gb << " GB RAM\n";
      }
      std::cout << "  model downloader: "
                << (tinto::ModelDownloaderAvailable() ? "curl available" : "curl missing") << "\n";
#ifdef TINTO_WITH_WHISPER
      std::cout << "  transcription: Whisper + Silero\n";
#else
      std::cout << "  transcription: not built in\n";
#endif
#ifdef TINTO_WITH_DIARIZATION
      std::cout << "  speaker diarization: sherpa-onnx (local CPU)\n";
#else
      std::cout << "  speaker diarization: not built in\n";
#endif
    }
    for (const auto& asset : assets) {
      const auto file = tinto::paths::models_dir() / asset.name;
      std::string label;
      if (asset.verifiable) {
        const tinto::ModelAsset check{asset.name.c_str(), "", asset.bytes, asset.sha256.c_str()};
        const auto state = tinto::InspectModel(file, check, detailed);
        if (state == tinto::ModelState::kReady) ++ready;
        else if (state == tinto::ModelState::kMissing && asset.pending_ok) ++pending;
        label = state == tinto::ModelState::kMissing && asset.pending_ok
                    ? "model pending (run tinto calibrate)"
                    : tinto::ToString(state);
        if (state == tinto::ModelState::kReady && !detailed) continue;
      } else {  // a pick the bench table cannot describe: presence is all that can be checked
        std::error_code ec;
        const bool present = std::filesystem::is_regular_file(file, ec);
        if (present) ++ready;
        else ++pending;
        label = present ? "ready (not verifiable)" : "model pending (run tinto calibrate)";
      }
      std::cout << "  " << asset.name << ": " << label << "\n";
    }
    const auto capture = tinto::ProbeCapture();
    const auto pid = tinto::ReadPid();
    const bool ok = profile.has_value() && ready + pending == assets.size();
    std::cout << command << ": " << (ok ? "ready" : "setup incomplete")
              << " (" << ready << '/' << assets.size() << " models"
              << (pending ? ", " + std::to_string(pending) + " pending" : "") << ", profile "
              << (profile ? "ready" : "missing or invalid") << ")\n";
    if (capture.enumerated && (capture.inputs || capture.outputs)) {
      std::cout << "  audio: " << capture.backend << ", " << capture.inputs
                << " input(s), " << capture.outputs << " output(s)\n";
    } else {
      std::cout << "  audio: no endpoints available in this session\n";
    }
    std::cout << "  worker: " << (tinto::IsProcessAlive(pid) ? "running" : "idle") << "\n";
    if (!ok) std::cout << "  run 'tinto init' to set up or repair the model cache\n";
    if (!capture.enumerated && detailed) {
      std::cout << "  check the Windows Audio service or the Linux PulseAudio/PipeWire session\n";
    }
    return ok ? 0 : 1;
  } catch (const std::exception& error) {
    std::cerr << command << ": " << error.what() << "\n";
    return 1;
  }
}

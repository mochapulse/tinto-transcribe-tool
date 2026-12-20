// `tinto health` and `tinto doctor`: the readiness report of this machine.
#include <filesystem>
#include <iostream>

#include "cli.hpp"
#include "tinto/app/serialization.hpp"

namespace tinto::cli {

int Diagnostics(tinto::app::App& app, bool detailed, bool json) {
  const char* command = detailed ? "doctor" : "health";
  const auto r = app.Health({detailed});
  if (json) {
    std::cout << tinto::app::ToJson(r) << "\n";
    if (!r.outcome.ok() && !r.outcome.message.empty()) return Finish(r.outcome);
    return r.ready ? 0 : 1;
  }
  // A failure with a message means the report could not be built; without one the report
  // is complete and says the setup is incomplete.
  if (!r.outcome.ok() && !r.outcome.message.empty()) return Finish(r.outcome);

  if (detailed) {
    std::cout << "tinto " << r.version << "\n"
              << "  data directory: " << std::filesystem::path(r.data_dir) << "\n"
              << "  profile: " << std::filesystem::path(r.profile_path) << "\n";
    if (r.has_profile) {
      std::cout << "  system: " << r.os << " / " << r.distro << ", " << r.cores_physical
                << " cores, " << r.ram_gb << " GB RAM\n";
    }
    std::cout << "  model downloader: " << (r.downloader_available ? "curl available" : "curl missing")
              << "\n"
              << "  transcription: " << (r.transcription_built_in ? "Whisper + Silero" : "not built in")
              << "\n"
              << "  speaker diarization: "
              << (r.diarization_built_in ? "sherpa-onnx (local CPU)" : "not built in") << "\n";
  }
  std::cout << "  CUDA capability: " << (r.cuda.available ? "available" : "unavailable")
            << (r.cuda.reason.empty() ? "" : "; " + r.cuda.reason) << "\n";
  for (const auto& asset : r.assets) {
    if (asset.shown) std::cout << "  " << asset.name << ": " << asset.label << "\n";
  }
  std::cout << command << ": " << (r.ready ? "ready" : "setup incomplete") << " ("
            << r.models_ready << '/' << r.models_total << " models"
            << (r.models_pending ? ", " + std::to_string(r.models_pending) + " pending" : "")
            << ", profile " << (r.has_profile ? "ready" : "missing or invalid") << ")\n";
  if (r.audio.enumerated && (r.audio.inputs || r.audio.outputs)) {
    std::cout << "  audio: " << r.audio.backend << ", " << r.audio.inputs << " input(s), "
              << r.audio.outputs << " output(s)\n";
  } else {
    std::cout << "  audio: no endpoints available in this session\n";
  }
  std::cout << "  worker: " << (r.worker_running ? "running" : "idle") << "\n";
  if (!r.ready) std::cout << "  run 'tinto init' to set up or repair the model cache\n";
  if (!r.audio.enumerated && detailed) {
    std::cout << "  check the Windows Audio service or the Linux PulseAudio/PipeWire session\n";
  }
  return r.ready ? 0 : 1;
}

}  // namespace tinto::cli

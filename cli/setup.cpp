// `tinto init` and `tinto calibrate`: argv in, the hardware profile report out.
#include <iostream>

#include "cli.hpp"
#include "tinto/app/serialization.hpp"

namespace tinto::cli {

int Init(tinto::app::App& app, const std::string& command, const std::vector<std::string>& rest,
         bool json) {
  tinto::app::SetupRequest request;
  request.calibrate_only = command == "calibrate";
  const bool allow_skip = command == "init";
  for (std::size_t i = 0; i < rest.size(); ++i) {
    const auto& arg = rest[i];
    if (allow_skip && (arg == "--skip-models" || arg == "-n")) request.skip_models = true;
    else if (arg == "--lazy") request.lazy = true;
    else if (arg == "--verify") request.verify = true;
    else if (arg == "--clip" && i + 1 < rest.size()) request.clip = rest[++i];
    else {
      std::cerr << command << ": unexpected argument; see 'tinto help " << command << "'\n";
      return 2;
    }
  }

  tinto::app::Progress progress;
  progress.log = json ? &std::cerr : &std::cout;
  progress.warning = [](const std::string& warning) { std::cerr << warning << "\n"; };
  auto result = app.Setup(request, progress);
  if (json) {
    if (result.outcome.ok() && !request.skip_models && !request.calibrate_only) {
      result.outcome = app.InstallModels(progress);
    }
    std::cout << tinto::app::ToJson(result) << "\n";
    return Finish(result.outcome);
  }
  if (!result.outcome.ok()) return Finish(result.outcome);

  const auto& p = result.profile;
  std::cout << "=== Hardware profile written to " << p.path << " ===\n"
            << "  CPU         : " << (p.cpu.empty() ? "unknown" : p.cpu) << " ("
            << p.cores_physical << "c / " << p.threads_logical
            << "t, AVX2=" << (p.avx2 ? "true" : "false") << ")\n"
            << "  RAM / VRAM  : " << p.ram_gb << " GB / " << p.vram_mb << " MB\n"
            << "  GPU / hint  : " << (p.gpu.empty() ? "unknown" : p.gpu) << " -> "
            << p.accel << "\n"
            << "  OS          : " << p.os << " / " << p.distro << "\n"
            << "--- chosen defaults (" << p.decision_source << ") ---\n"
            << "  transcription : " << p.transcription_model << " (threads="
            << p.threads_batch << ")\n"
            << "  diarization   : " << p.diarization_model << "\n"
            << "  lang=" << p.lang << "  backend=" << p.backend << "\n";
  std::cout << "  CUDA capability: " << (result.cuda.available ? "available" : "unavailable")
            << (result.cuda.reason.empty() ? "" : "; " + result.cuda.reason) << "\n";
  if (p.decision_source == "built-in default table") {
    std::cout << "  note: no bench table found; using the built-in default table "
                 "(one model per machine)\n";
  }
  if (!request.skip_models && !request.calibrate_only) {
    return Finish(app.InstallModels(progress));
  }
  return 0;
}

}  // namespace tinto::cli

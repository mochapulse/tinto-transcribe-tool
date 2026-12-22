// `tinto init` and `tinto calibrate`: argv in, the hardware profile report out.
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "cli.hpp"
#include "tinto/app/serialization.hpp"

namespace tinto::cli {
namespace {

bool InteractiveTerminal() {
#ifdef _WIN32
  return _isatty(_fileno(stdin)) && _isatty(_fileno(stdout));
#else
  return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
#endif
}

int InstallCuda(app::App& app, bool json, const app::Progress& progress,
                std::uint64_t expected_bytes = 0) {
  const auto result = app.SetupCuda({true, expected_bytes}, progress);
  if (json) {
    std::cout << app::ToJson(result) << '\n';
  } else if (result.outcome.ok()) {
    std::cout << "CUDA is ready for Whisper transcription.\n";
  }
  return Finish(result.outcome);
}

enum class SetupChoice { kConfigure, kExit, kFailed };

SetupChoice SetupMenu(app::App& app, const app::Progress& progress) {
  auto cuda = app.SetupCuda({});
  for (;;) {
    std::cout << "\n=== tinto setup ===\n"
              << "CUDA: " << (cuda.backend.available ? "ready" :
                              cuda.installed ? "installed, unavailable" : "unavailable")
              << "\n" << cuda.compatibility
              << "\n  1) Set up the machine profile and models\n";
    if (cuda.download_bytes) {
      std::ostringstream size;
      size << std::fixed << std::setprecision(1) << cuda.download_bytes / (1024.0 * 1024.0);
      std::cout << "  2) Download and enable CUDA (" << size.str() << " MiB)\n";
    }
    std::cout << "  0) Exit\nSelect an option [1]: " << std::flush;
    std::string choice;
    if (!std::getline(std::cin, choice) || choice == "0") return SetupChoice::kExit;
    if (choice.empty() || choice == "1") return SetupChoice::kConfigure;
    if (choice == "2" && cuda.download_bytes) {
      if (InstallCuda(app, false, progress, cuda.download_bytes)) return SetupChoice::kFailed;
      cuda = app.SetupCuda({});
    } else {
      std::cout << "Choose one of the listed options.\n";
    }
  }
}

}  // namespace

int Init(tinto::app::App& app, const std::string& command, const std::vector<std::string>& rest,
         bool json) {
  tinto::app::SetupRequest request;
  request.calibrate_only = command == "calibrate";
  const bool allow_skip = command == "init";
  tinto::app::Progress progress;
  progress.log = json ? &std::cerr : &std::cout;
  progress.warning = [](const std::string& warning) { std::cerr << warning << "\n"; };
  if (allow_skip && rest == std::vector<std::string>{"--cuda"}) {
    return InstallCuda(app, json, progress);
  }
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

  if (allow_skip && rest.empty() && !json && InteractiveTerminal()) {
    const auto choice = SetupMenu(app, progress);
    if (choice != SetupChoice::kConfigure) return choice == SetupChoice::kFailed ? 1 : 0;
  }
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

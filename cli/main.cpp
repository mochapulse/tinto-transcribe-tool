// tinto CLI entry point.
//
// Staged-job command surface (see odd/pipeline/staged-jobs):
//   tinto init | record | jobs | status | start | stop | resume | align |
//   health | doctor | help

#include <algorithm>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "diagnostics.hpp"
#include "help.hpp"
#include "record.hpp"
#include "stages.hpp"
#include "tinto/model_install.hpp"
#include "tinto/paths.hpp"
#include "tinto/profile.hpp"
#include "tinto/version.hpp"

namespace {

int CmdInit(bool skip_models) {
  tinto::paths::ensure_layout();
  const tinto::Profile p = tinto::DetectAndDecide();
  try {
    tinto::WriteProfile(p);
  } catch (const std::exception& e) {
    std::cerr << "init: " << e.what() << "\n";
    return 1;
  }

  std::cout << "=== Hardware profile written to " << tinto::paths::profile().string()
            << " ===\n"
            << "  CPU         : " << (p.cpu.empty() ? "unknown" : p.cpu) << " ("
            << p.cores_physical << "c / " << p.threads_logical
            << "t, AVX2=" << (p.avx2 ? "true" : "false") << ")\n"
            << "  RAM / VRAM  : " << p.ram_gb << " GB / " << p.vram_mb << " MB\n"
            << "  GPU / accel : " << (p.gpu.empty() ? "unknown" : p.gpu) << " -> "
            << p.accel << "\n"
            << "  OS          : " << p.os << " / " << p.distro << "\n"
            << "--- chosen defaults (" << p.decision_source << ") ---\n"
            << "  transcription : " << p.transcription_model << " (threads="
            << p.threads_batch << ")\n"
            << "  diarization   : " << p.diarization_model << "\n"
            << "  lang=" << p.lang << "  backend=" << p.backend << "\n";
  if (p.decision_source != "bench-table") {
    std::cout << "  note: no bench table found; using the built-in default table "
                 "(one model per machine)\n";
  }
  if (!skip_models) {
    try {
      tinto::InstallModels(std::cout);
    } catch (const std::exception& error) {
      std::cerr << "init: " << error.what() << "\n";
      return 1;
    }
  }

  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> args(argv + 1, argv + argc);

  if (args.empty() || args[0] == "--help" || args[0] == "-h") {
    return PrintHelp(std::cout);
  }
  if (args[0] == "--version" || args[0] == "-v" || args[0] == "-V") {
    std::cout << tinto::kVersion << "\n";
    return 0;
  }

  const std::string command = args[0];
  std::vector<std::string> rest(args.begin() + 1, args.end());
  if (std::any_of(rest.begin(), rest.end(), [](const auto& arg) {
        return arg == "-h" || arg == "--help";
      })) {
    return PrintHelp(std::cout, command);
  }
  if (command == "help" && rest.size() <= 1) {
    return rest.empty() ? PrintHelp(std::cout) : PrintHelp(std::cout, rest[0]);
  }
  if (command == "init") {
    if (rest.empty()) return CmdInit(false);
    if (rest.size() == 1 && (rest[0] == "--skip-models" || rest[0] == "-n")) {
      return CmdInit(true);
    }
  } else if (command == "record") {
    return CmdRecord(rest);
  } else if (command == "jobs") {
    return CmdJobs(rest);
  } else if (command == "status") {
    return CmdStatus(rest);
  } else if (command == "start") {
    return CmdStart(rest);
  } else if (command == "resume") {
    return CmdResume(rest);
  } else if (command == "stop") {
    return CmdStop(rest);
  } else if (command == "align") {
    return CmdAlign(rest);
  } else if (command == "health" || command == "doctor") {
    if (rest.empty()) return CmdDiagnostics(command == "doctor");
  } else {
    return PrintHelp(std::cerr, command);
  }

  std::cerr << command << ": unexpected argument; see 'tinto help " << command << "'\n";
  return 2;
}

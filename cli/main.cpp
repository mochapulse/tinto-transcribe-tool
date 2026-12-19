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

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "diagnostics.hpp"
#include "help.hpp"
#include "record.hpp"
#include "stages.hpp"
#include "tinto/bench_table.hpp"
#include "tinto/calibrate.hpp"
#include "tinto/downloader.hpp"
#include "tinto/model_install.hpp"
#include "tinto/paths.hpp"
#include "tinto/profile.hpp"
#include "tinto/version.hpp"

namespace {

// Measures this machine and picks the transcription model (plan D9, T21). Updates `p`.
void Calibrate(tinto::Profile& p, const tinto::CalibrateOptions& options) {
  tinto::BenchTable table;
  const auto table_path = tinto::FindBenchTablePath();
  std::string error;
  const bool have_table = !table_path.empty() && tinto::LoadBenchTable(table_path, table, error);
  if (!error.empty()) std::cerr << "calibrate: ignoring bench table: " << error << "\n";
  const auto downloader = tinto::MakeCurlDownloader();
  const auto runner = tinto::MakeWhisperProbeRunner(p);
  tinto::CalibrateEnv env;
  env.downloader = downloader.get();
  env.runner = runner.get();
  env.out = &std::cout;
  env.models_dir = tinto::paths::models_dir();
  env.cache_dir = tinto::paths::home() / "cache";
  for (const auto& asset : tinto::RequiredModels()) env.builtin_assets.push_back(asset);
  const auto outcome = tinto::Calibrate(p, have_table ? &table : nullptr, options, env);
  p.transcription_model = outcome.transcription_model;
  p.diarization_model = outcome.diarization_model;
  p.decision_source = outcome.decision_source;
}

struct SetupArgs {
  bool skip_models = false;
  tinto::CalibrateOptions calibrate;
};

// Parses the options shared by `init` and `calibrate`; false (with a message) when invalid.
bool ParseSetupArgs(const std::string& command, const std::vector<std::string>& rest,
                    bool allow_skip, SetupArgs& out) {
  for (std::size_t i = 0; i < rest.size(); ++i) {
    const auto& arg = rest[i];
    if (allow_skip && (arg == "--skip-models" || arg == "-n")) out.skip_models = true;
    else if (arg == "--lazy") out.calibrate.lazy = true;
    else if (arg == "--verify") out.calibrate.verify = true;
    else if (arg == "--clip" && i + 1 < rest.size()) out.calibrate.clip_override = rest[++i];
    else {
      std::cerr << command << ": unexpected argument; see 'tinto help " << command << "'\n";
      return false;
    }
  }
  if (out.calibrate.lazy && out.calibrate.verify) {
    std::cerr << command << ": --verify needs the model on disk and cannot be combined with --lazy\n";
    return false;
  }
  return true;
}

int CmdInit(const SetupArgs& args, bool calibrate_only = false) {
  const bool skip_models = args.skip_models;
  const char* const command = calibrate_only ? "calibrate" : "init";
  tinto::paths::ensure_layout();
  tinto::Profile p = tinto::DetectAndDecide();
  if (!skip_models) Calibrate(p, args.calibrate);
  try {
    tinto::WriteProfile(p);
  } catch (const std::exception& e) {
    std::cerr << command << ": " << e.what() << "\n";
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
  if (p.decision_source == "built-in default table") {
    std::cout << "  note: no bench table found; using the built-in default table "
                 "(one model per machine)\n";
  }
  if (!skip_models && !calibrate_only) {
    try {
      tinto::InstallSupportModels(std::cout);
    } catch (const std::exception& error) {
      std::cerr << "init: " << error.what() << "\n";
      return 1;
    }
  }

  return 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);  // paths and messages are UTF-8 (see tinto.manifest)
#endif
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
  if (command == "init" || command == "calibrate") {
    SetupArgs setup;
    if (!ParseSetupArgs(command, rest, command == "init", setup)) return 2;
    return CmdInit(setup, command == "calibrate");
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

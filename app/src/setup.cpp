// init and calibrate: detect the machine, pick the transcription model, write the profile.
#include <exception>
#include <sstream>

#include "tinto/app/app.hpp"
#include "tinto/bench_table.hpp"
#include "tinto/calibrate.hpp"
#include "tinto/cuda_addon.hpp"
#include "tinto/downloader.hpp"
#include "tinto/model_install.hpp"
#include "tinto/paths.hpp"
#include "tinto/profile.hpp"

namespace tinto::app {

namespace {

// Measures this machine and picks the transcription model (plan D9, T21). Updates `p`.
void Calibrate(tinto::Profile& p, const tinto::CalibrateOptions& options, std::ostream& log,
               const Progress& progress, SetupResult& result) {
  tinto::BenchTable table;
  const auto table_path = tinto::FindBenchTablePath();
  std::string error;
  const bool have_table = !table_path.empty() && tinto::LoadBenchTable(table_path, table, error);
  if (!error.empty()) {
    const std::string warning = "calibrate: ignoring bench table: " + error;
    result.warnings.push_back(warning);
    if (progress.warning) progress.warning(warning);
  }
  const auto downloader = tinto::MakeCurlDownloader();
  const auto runner = tinto::MakeWhisperProbeRunner(p);
  tinto::CalibrateEnv env;
  env.downloader = downloader.get();
  env.runner = runner.get();
  env.out = &log;
  env.models_dir = tinto::paths::models_dir();
  env.cache_dir = tinto::paths::home() / "cache";
  for (const auto& asset : tinto::RequiredModels()) env.builtin_assets.push_back(asset);
  const auto outcome = tinto::Calibrate(p, have_table ? &table : nullptr, options, env);
  p.transcription_model = outcome.transcription_model;
  p.diarization_model = outcome.diarization_model;
  p.decision_source = outcome.decision_source;
  // For callers that do not keep the progress lines. The command line already printed them.
  for (const auto& warning : outcome.warnings) result.warnings.push_back("calibrate: " + warning);
}

ProfileInfo InfoOf(const tinto::Profile& p) {
  ProfileInfo info;
  info.path = tinto::paths::profile().string();
  info.os = p.os;
  info.distro = p.distro;
  info.cpu = p.cpu;
  info.cores_physical = p.cores_physical;
  info.threads_logical = p.threads_logical;
  info.ram_gb = p.ram_gb;
  info.vram_mb = p.vram_mb;
  info.avx2 = p.avx2;
  info.gpu = p.gpu;
  info.accel = p.accel;
  info.transcription_model = p.transcription_model;
  info.diarization_model = p.diarization_model;
  info.decision_source = p.decision_source;
  info.threads_batch = p.threads_batch;
  info.lang = p.lang;
  info.backend = p.backend;
  return info;
}

}  // namespace

SetupResult App::Setup(const SetupRequest& request, const Progress& progress) {
  SetupResult result;
  const char* const command = request.calibrate_only ? "calibrate" : "init";
  if (request.lazy && request.verify) {
    result.outcome = Usage(std::string(command) +
                           ": --verify needs the model on disk and cannot be combined with --lazy");
    return result;
  }
  std::ostringstream discarded;
  std::ostream& log = progress.log ? *progress.log : discarded;
  tinto::paths::ensure_layout();
  tinto::Profile p = tinto::DetectAndDecide();
  if (services_.cuda_probe) result.cuda = services_.cuda_probe();
  if (!request.skip_models) {
    tinto::CalibrateOptions options;
    options.lazy = request.lazy;
    options.verify = request.verify;
    options.clip_override = request.clip;
    Calibrate(p, options, log, progress, result);
  }
  try {
    tinto::WriteProfile(p);
  } catch (const std::exception& e) {
    result.outcome = Failure(std::string(command) + ": " + e.what());
    return result;
  }
  result.profile = InfoOf(p);
  return result;
}

SetupResult App::Init(const SetupRequest& request, const Progress& progress) {
  auto result = Setup(request, progress);
  if (result.outcome.ok() && !request.skip_models && !request.calibrate_only) {
    result.outcome = InstallModels(progress);
  }
  return result;
}

CudaSetupResult App::SetupCuda(const CudaSetupRequest& request, const Progress& progress) {
  CudaSetupResult result;
  if (request.install) {
    const auto downloader = tinto::MakeCurlDownloader();
    const auto error = tinto::InstallCudaAddon(*downloader, progress.log, request.expected_bytes);
    if (!error.empty()) result.outcome = Failure("init: " + error);
  }
  const auto status = tinto::InspectCudaAddon(true, !request.install);
  result.backend = {status.backend.available, status.backend.reason};
  result.installed = status.installed;
  result.compatible = status.compatible;
  result.compatibility = status.compatibility;
  result.download_bytes = status.download_bytes;
  return result;
}

Outcome App::InstallModels(const Progress& progress) {
  std::ostringstream discarded;
  try {
    tinto::InstallSupportModels(progress.log ? *progress.log : discarded);
  } catch (const std::exception& error) {
    return Failure(std::string("init: ") + error.what());
  }
  return {};
}

}  // namespace tinto::app

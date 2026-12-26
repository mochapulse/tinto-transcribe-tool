#include "tinto/cuda_addon.hpp"
// The product services: real models and the real capture pipeline.
#include "tinto/app/real_services.hpp"

#include <iostream>
#include <filesystem>
#include <utility>

#include "tinto/config.hpp"
#include "tinto/bench_table.hpp"
#include "tinto/capture_factory.hpp"
#include "tinto/diarization.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/models.hpp"
#include "tinto/paths.hpp"
#include "tinto/pipeline.hpp"
#include "tinto/transcriber_factory.hpp"

namespace tinto::app {

namespace {

namespace fs = std::filesystem;

fs::path DiarizationModels() { return tinto::paths::models_dir() / "diarization"; }

class RealModels : public IModelFactory {
 public:
  // --model accepts a ggml file or a model identifier; the default is the profile's
  // transcription model (the measured pick, plan T17).
  bool ResolveTranscriptionModel(const std::string& configured, ResolvedModel& out,
                                 std::string& error) override {
#ifndef TINTO_WITH_WHISPER
    (void)configured;
    (void)out;
    error = "this build has no Whisper support";
    return false;
#else
    const std::string wanted = configured.empty() ? "small" : configured;
    std::error_code ec;
    if (fs::is_regular_file(wanted, ec)) {
      out.path = wanted;
    } else {
      bool known = false;
      out.path = tinto::FindAsrModelById(wanted, known);
      if (!known) {
        error = "unknown model '" + wanted + "' (use base, small, medium, turbo or a ggml file)";
        return false;
      }
      if (out.path.empty()) {
        error = "no " + wanted + " model found in " + tinto::paths::models_dir().string() +
                "; run 'tinto init'";
        return false;
      }
    }
    out.id = fs::path(out.path).stem().string();
    return true;
#endif
  }

  std::unique_ptr<ITranscriber> MakeTranscriber(const ResolvedModel& model, const std::string& lang,
                                                int threads) override {
#ifdef TINTO_WITH_WHISPER
    return tinto::MakeWhisperTranscriber(model.path, lang, threads);
#else
    (void)model;
    (void)lang;
    (void)threads;
    return nullptr;
#endif
  }

  std::string DiarizationModelId(const std::string& configured) override {
    return configured.empty() ? tinto::kBuiltinDiarizationModel : configured;
  }

  bool CheckDiarizationModels(std::string& error) override {
#ifndef TINTO_WITH_DIARIZATION
    error = "this build has no speaker diarization support";
    return false;
#else
    for (const auto& file : {tinto::ChooseSegmentation(DiarizationModels()).file,
                             DiarizationModels() / "embedding.onnx"}) {
      std::error_code ec;
      if (!fs::is_regular_file(file, ec)) {
        error = "speaker model " + file.string() + " is missing; run 'tinto init'";
        return false;
      }
    }
    return true;
#endif
  }

  std::unique_ptr<IDiarizer> MakeDiarizer(int threads, int speakers) override {
    return tinto::MakeSherpaDiarizer(DiarizationModels(), threads, speakers);
  }
};

tinto::CaptureSelection ToCore(Source source) {
  switch (source) {
    case Source::kInput: return tinto::CaptureSelection::kInput;
    case Source::kSystem: return tinto::CaptureSelection::kSystem;
    case Source::kBoth: return tinto::CaptureSelection::kBoth;
    case Source::kDefault: break;
  }
  return tinto::CaptureSelection::kDefault;
}

// Capture (microphone, loopback or an injected source), the VAD gate and the job recorder.
class RealRecorder : public IRecordBackend {
 public:
  RealRecorder(CaptureFactory capture, std::function<bool()> finished)
      : capture_(std::move(capture)), finished_(std::move(finished)) {}

  bool Check(std::string& error) override {
    // Recording keeps speech only, so the VAD model is always needed.
    vad_model_ = tinto::FindVadModel();
    if (vad_model_.empty()) {
      error = "no VAD model found in " + tinto::paths::models_dir().string();
      return false;
    }
    return true;
  }

  bool Run(const RecordRun& run, std::string&) override {
    tinto::Config cfg = tinto::DefaultConfig();
    cfg.source = ToCore(run.source);
    cfg.device = run.device;
    cfg.foreground = run.foreground;
    tinto::Pipeline::ModelPaths model_paths;
    model_paths.vad_model = vad_model_;
    tinto::Pipeline pipeline(cfg, std::move(model_paths));
    pipeline.SetJobId(run.job_id);
    if (capture_) pipeline.SetCapture(capture_());
    if (!pipeline.Start() || !run.worker->Publish()) return false;
    if (run.ready) run.ready();
    pipeline.Run([worker = run.worker, this] {
                   return worker->StopRequested() || (finished_ && finished_()); },
                 [worker = run.worker] { return worker->CancelRequested(); });
    return true;
  }

 private:
  CaptureFactory capture_;
  std::function<bool()> finished_;
  std::string vad_model_;
};

}  // namespace

Services MakeRealServices(CaptureFactory capture, std::function<bool()> source_finished) {
  Services services;
  services.cuda_probe = [] {
    const auto result = tinto::InspectCudaAddon(false).backend;
    return CudaCapability{result.available, result.reason};
  };
  services.list_inputs = [] { return tinto::ListCaptureInputs(); };
  services.models = std::make_shared<RealModels>();
  services.recorder = std::make_shared<RealRecorder>(std::move(capture), std::move(source_finished));
#ifdef __linux__
  services.notify = [](const Alert& alert) {
    std::string error;
    if (!SendDesktopNotification(alert, std::chrono::seconds(3), error)) {
      std::cerr << "notification not delivered: " << error << '\n';
    }
  };
#endif
  return services;
}

}  // namespace tinto::app

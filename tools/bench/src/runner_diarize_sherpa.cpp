// Diarization runner over the product's sherpa-onnx pipeline (tinto::AnalyzeSpeakers).
#include <ctime>
#include <filesystem>
#include <stdexcept>

#include "bench/runner_diarize.hpp"
#include "bench/sha256.hpp"
#include "tinto/diarization.hpp"
#include "tinto/storage.hpp"

namespace fs = std::filesystem;

namespace tinto::bench {
namespace {

class SherpaRunner : public Runner {
 public:
  explicit SherpaRunner(SherpaSpec spec) : spec_(std::move(spec)) {}
  ~SherpaRunner() override {
    std::error_code ec;
    if (!stage_.empty()) fs::remove_all(stage_, ec);
  }

  std::string Name() const override { return "sherpa"; }
  Task GetTask() const override { return Task::kDiarize; }

  ModelInfo Model() const override {
    std::error_code ec;
    ModelInfo info;
    info.id = "sherpa-onnx/" + fs::path(spec_.segmentation_model).parent_path().filename().string() +
              "+" + fs::path(spec_.embedding_model).stem().string();
    info.file = spec_.segmentation_model;
    info.size_bytes = static_cast<std::int64_t>(fs::file_size(spec_.segmentation_model, ec)) +
                      static_cast<std::int64_t>(fs::file_size(spec_.embedding_model, ec));
    return info;
  }

  std::map<std::string, std::string> Settings() const override {
    return {{"threads", std::to_string(spec_.threads)},
            {"speakers", spec_.speakers == 0 ? "auto" : std::to_string(spec_.speakers)},
            {"segmentation_file", fs::path(spec_.segmentation_model).filename().string()},
            {"segmentation_sha256", Sha256FileHex(spec_.segmentation_model)},
            {"embedding_file", fs::path(spec_.embedding_model).filename().string()},
            {"embedding_sha256", Sha256FileHex(spec_.embedding_model)}};
  }

  void Load() override {
    for (const auto& p : {spec_.segmentation_model, spec_.embedding_model}) {
      if (!fs::is_regular_file(p)) throw std::runtime_error("missing model file: " + p);
    }
    // The product looks for fixed file names inside one folder; stage links to the candidates.
    stage_ = fs::temp_directory_path() / ("tinto-bench-sherpa-" + Sha256Hex(spec_.segmentation_model +
                                                                           std::to_string(::time(nullptr))).substr(0, 12));
    fs::create_directories(stage_);
    Stage(spec_.segmentation_model, stage_ / "segmentation.int8.onnx");
    Stage(spec_.embedding_model, stage_ / "embedding.onnx");
  }

  std::vector<SpeakerTurn> Diarize(const std::string& wav_path) override {
    const std::vector<float> samples = tinto::ReadMonoWav(wav_path);
    const auto turns = tinto::AnalyzeSpeakers(samples, stage_, spec_.threads, spec_.speakers);
    std::vector<SpeakerTurn> out;
    for (const auto& t : turns) out.push_back({t.start_sec, t.end_sec, "S" + std::to_string(t.cluster)});
    return out;
  }

 private:
  static void Stage(const std::string& from, const fs::path& to) {
    std::error_code ec;
    fs::create_symlink(fs::absolute(from), to, ec);
    if (ec) fs::copy_file(from, to);  // Windows without symlink rights
  }

  SherpaSpec spec_;
  fs::path stage_;
};

}  // namespace

std::unique_ptr<Runner> MakeSherpaRunner(const SherpaSpec& spec) {
  return std::make_unique<SherpaRunner>(spec);
}

}  // namespace tinto::bench

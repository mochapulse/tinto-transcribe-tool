#include "bench/runner_whisper.hpp"

#include <algorithm>
#include <filesystem>
#include <thread>

#include <whisper.h>

#include "bench/catalog.hpp"
#include "bench/results.hpp"
#include "bench/sampler.hpp"
#include "bench/split.hpp"
#include "tinto/storage.hpp"
#include "tinto/transcriber_factory.hpp"

namespace fs = std::filesystem;

namespace tinto::bench {

namespace {

class WhisperRunner final : public Runner {
 public:
  WhisperRunner(std::string file, std::string id, double split_sec)
      : file_(std::move(file)), id_(id.empty() ? WhisperModelId(file_) : std::move(id)), split_sec_(split_sec) {
    system_info_ = whisper_print_system_info();
    gpu_ = GpuBackendInSystemInfo(system_info_);
    threads_ = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
  }

  std::string Name() const override { return "whisper"; }
  Task GetTask() const override { return Task::kTranscribe; }
  ModelInfo Model() const override {
    std::error_code ec;
    return {id_, file_, static_cast<std::int64_t>(fs::file_size(file_, ec))};
  }
  std::map<std::string, std::string> Settings() const override {
    std::map<std::string, std::string> s = {{"language", "es"},
                                            {"sampling", "greedy"},
                                            {"threads", std::to_string(threads_)},
                                            {"accel_used", gpu_ ? "gpu" : "cpu"},
                                            {"backend", "whisper.cpp"}};
    // Whole-recording decoding is the default and the product's behaviour; chunking is recorded when used.
    if (split_sec_ > 0) s["chunking"] = "pause-split-" + std::to_string(static_cast<int>(split_sec_)) + "s";
    return s;
  }

  void Load() override {
    std::error_code ec;
    if (!fs::is_regular_file(file_, ec)) throw std::runtime_error("model file not found: " + file_);
    const std::int64_t size = static_cast<std::int64_t>(fs::file_size(file_, ec));
    const VramInfo vram = QueryVram();
    const FitResult fit = WeightsFit(size, gpu_, FreeRamBytes(), vram.available, vram.free_mb);
    if (!fit.ok) {
      throw DoesNotFit("model weights on " + std::string(gpu_ ? "GPU" : "CPU") + ": " + fit.reason);
    }
    transcriber_ = MakeWhisperTranscriber(file_, "es", threads_);
  }

  TranscribeOutput Transcribe(const std::string& wav_path) override {
    const std::vector<float> samples = ReadMonoWav(wav_path);
    // Whole recording (default) or consecutive pause-aligned chunks, each decoded on its own.
    Transcript t;
    TranscribeOutput out;
    for (const Chunk& c : SplitAtPauses(samples, 16000, split_sec_)) {
      const Transcript part = transcriber_->Transcribe(samples.data() + c.begin, c.end - c.begin, 16000, nullptr);
      if (!part.text.empty()) t.text += (t.text.empty() ? "" : " ") + part.text;
      const double offset = static_cast<double>(c.begin) / 16000.0;
      for (const auto& token : part.tokens) out.segments.push_back({token.start_sec + offset, token.end_sec + offset, token.text});
    }
    if (t.text.empty() && samples.size() > 5 * 16000) {
      // The product factory yields empty transcripts when the model fails to load.
      throw std::runtime_error("empty transcript: the model failed to load or produced no text");
    }
    out.text = t.text;
    return out;
  }

 private:
  std::string file_, id_, system_info_;
  bool gpu_ = false;
  int threads_ = 1;
  double split_sec_ = 0;
  std::unique_ptr<ITranscriber> transcriber_;
};

}  // namespace

std::unique_ptr<Runner> MakeWhisperRunner(const std::string& model_file, const std::string& model_id,
                                      double split_sec) {
  return std::make_unique<WhisperRunner>(model_file, model_id, split_sec);
}

}  // namespace tinto::bench

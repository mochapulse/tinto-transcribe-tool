#include "fake_models.hpp"

#include <thread>

namespace tinto::sandbox {

namespace {

using namespace tinto::app;

void Delay(std::chrono::milliseconds delay) {
  if (delay.count() > 0) std::this_thread::sleep_for(delay);
}

class FakeTranscriber : public ITranscriber {
 public:
  FakeTranscriber(std::string model, std::chrono::milliseconds delay)
      : model_(std::move(model)), delay_(delay) {}
  Transcript Transcribe(const float*, std::size_t count, std::uint32_t,
                        const CancelTranscription& cancel) override {
    Delay(delay_);
    Transcript t;
    if (cancel && cancel()) {
      t.interrupted = true;
      return t;
    }
    t.text = "[sandbox " + model_ + "] " + std::to_string(count) + " frames";
    return t;
  }

 private:
  std::string model_;
  std::chrono::milliseconds delay_;
};

class FakeDiarizer : public IDiarizer {
 public:
  explicit FakeDiarizer(std::chrono::milliseconds delay) : delay_(delay) {}
  std::string ModelId() const override { return "sandbox-diarizer"; }
  bool SupportsIncremental() const override { return true; }
  std::optional<std::vector<SpeakerTurn>> Diarize(
      const std::vector<float>& samples, const std::function<bool(double)>& progress) override {
    if (!progress(50.0)) return std::nullopt;
    return std::vector<SpeakerTurn>{{0.0, static_cast<double>(samples.size()) / 16000.0, 0}};
  }
  std::vector<SpeakerTurn> Process(const std::vector<float>&, std::uint64_t from, std::uint64_t to,
                                   std::string&) override {
    Delay(delay_);
    return {{static_cast<double>(from) / 16000.0, static_cast<double>(to) / 16000.0,
             static_cast<int>((from / 16000) % 2)}};
  }

 private:
  std::chrono::milliseconds delay_;
};

class FakeModels : public IModelFactory {
 public:
  explicit FakeModels(std::chrono::milliseconds delay) : delay_(delay) {}
  bool ResolveTranscriptionModel(const std::string& configured, ResolvedModel& out,
                                 std::string&) override {
    out.id = configured.empty() ? "sandbox-model" : configured;
    out.path = out.id;
    return true;
  }
  std::unique_ptr<ITranscriber> MakeTranscriber(const ResolvedModel& model, const std::string&,
                                                int) override {
    return std::make_unique<FakeTranscriber>(model.id, delay_);
  }
  std::string DiarizationModelId(const std::string&) override { return "sandbox-diarizer"; }
  bool CheckDiarizationModels(std::string&) override { return true; }
  std::unique_ptr<IDiarizer> MakeDiarizer(int, int) override {
    return std::make_unique<FakeDiarizer>(delay_);
  }
  StageTuning Tuning() const override {
    StageTuning tuning;
    tuning.transcribe_window_frames = 16000;
    tuning.transcribe_poll_interval = std::chrono::milliseconds(50);
    tuning.diarize_chunk_frames = 16000;
    return tuning;
  }

 private:
  std::chrono::milliseconds delay_;
};

}  // namespace

std::shared_ptr<IModelFactory> MakeFakeModels(std::chrono::milliseconds delay) {
  return std::make_shared<FakeModels>(delay);
}

}  // namespace tinto::sandbox

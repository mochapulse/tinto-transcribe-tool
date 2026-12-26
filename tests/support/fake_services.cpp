#include "fake_services.hpp"

#include <fstream>
#include <chrono>
#include <cstdlib>
#include <thread>

#include "tinto/job_recorder.hpp"

namespace tinto::testsupport {

namespace {

using namespace tinto::app;

std::string Env(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}

int EnvInt(const char* name, int fallback) {
  const auto v = Env(name);
  return v.empty() ? fallback : std::atoi(v.c_str());
}

// Ends the process without any cleanup, as a crash would, when the test asks for this point.
void CrashAt(const char* point) {
  if (Env("TINTO_TEST_FAKE_CRASH") == point) std::_Exit(3);
}

class FakeTranscriber : public tinto::ITranscriber {
 public:
  explicit FakeTranscriber(std::string model) : model_(std::move(model)) {}
  tinto::Transcript Transcribe(const float*, std::size_t count, std::uint32_t,
                               const tinto::CancelTranscription& cancel) override {
    std::this_thread::sleep_for(std::chrono::milliseconds(EnvInt("TINTO_TEST_FAKE_DELAY_MS", 0)));
    tinto::Transcript t;
    if (cancel && cancel()) {
      t.interrupted = true;
      return t;
    }
    t.text = "[fake " + model_ + "] " + std::to_string(count) + " frames";
    return t;
  }

 private:
  std::string model_;
};

class FakeDiarizer : public tinto::IDiarizer {
 public:
  std::string ModelId() const override { return "fake-diarizer"; }
  bool SupportsIncremental() const override { return true; }
  std::optional<std::vector<tinto::SpeakerTurn>> Diarize(
      const std::vector<float>& samples, const std::function<bool(double)>& progress) override {
    if (!progress(50.0)) return std::nullopt;
    return std::vector<tinto::SpeakerTurn>{
        {0.0, static_cast<double>(samples.size()) / 16000.0, 0}};
  }
  std::vector<tinto::SpeakerTurn> Process(const std::vector<float>&, std::uint64_t from,
                                          std::uint64_t to, std::string&) override {
    std::this_thread::sleep_for(std::chrono::milliseconds(EnvInt("TINTO_TEST_FAKE_DELAY_MS", 0)));
    return {{static_cast<double>(from) / 16000.0, static_cast<double>(to) / 16000.0,
             static_cast<int>((from / 16000) % 2)}};
  }
};

class FakeModels : public IModelFactory {
 public:
  bool ResolveTranscriptionModel(const std::string& configured, ResolvedModel& out,
                                 std::string&) override {
    out.id = configured.empty() ? "fake-model" : configured;
    out.path = out.id;
    return true;
  }
  std::unique_ptr<ITranscriber> MakeTranscriber(const ResolvedModel& model, const std::string&,
                                                int) override {
    CrashAt("model-load");
    return std::make_unique<FakeTranscriber>(model.id);
  }
  std::string DiarizationModelId(const std::string&) override { return "fake-diarizer"; }
  bool CheckDiarizationModels(std::string&) override { return true; }
  std::unique_ptr<IDiarizer> MakeDiarizer(int, int) override {
    return std::make_unique<FakeDiarizer>();
  }
  StageTuning Tuning() const override {
    StageTuning tuning;
    tuning.transcribe_window_frames = 16000;
    tuning.transcribe_poll_interval = std::chrono::milliseconds(50);
    tuning.diarize_chunk_frames = 16000;
    return tuning;
  }
};

// A steady stream of synthetic speech instead of a microphone.
class FakeRecorder : public IRecordBackend {
 public:
  bool Check(std::string&) override {
    // The detached worker is the process that has the job in its environment.
    if (!Env("TINTO_RECORD_JOB").empty()) CrashAt("record-check");
    return true;
  }
  bool Run(const RecordRun& run, std::string& error) override {
    std::this_thread::sleep_for(
        std::chrono::milliseconds(EnvInt("TINTO_TEST_FAKE_START_DELAY_MS", 0)));
    CrashAt("record-run");
    const auto wall_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();
    tinto::JobRecorder recorder(run.job_id, static_cast<std::int64_t>(wall_ms));
    recorder.set_commit_interval(std::chrono::milliseconds(100));
    if (!recorder.Open()) {
      error = recorder.error();
      return false;
    }
    if (!run.worker->Publish()) {
      recorder.Close(tinto::JobState::kFailed, "worker could not publish itself");
      return false;
    }
    CrashAt("record-open");  // recording, before any automatic stage was launched
    if (Env("TINTO_TEST_FAKE_CRASH") == "record-audio") {  // the same, with one second saved
      recorder.AddSegment({0.0, 1.0, std::vector<float>(16000, 0.5f)});
      recorder.Commit();
      CrashAt("record-audio");
    }
    if (run.ready) run.ready();
    double clock = 0.0;
    while (!run.worker->StopRequested()) {
      tinto::SpeechSegment segment{clock, clock + 0.1, std::vector<float>(1600, 0.5f)};
      clock += 0.1;
      if (!recorder.AddSegment(segment) || !recorder.Tick(std::chrono::steady_clock::now())) {
        error = recorder.error();
        recorder.Close(tinto::JobState::kFailed, recorder.error());
        return false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    recorder.Close(tinto::JobState::kComplete);
    return true;
  }
};

}  // namespace

Services MakeFakeServices() {
  Services services;
  services.models = std::make_shared<FakeModels>();
  services.recorder = std::make_shared<FakeRecorder>();
  services.list_inputs = [] {
    return std::vector<std::string>{"Fake microphone", "Fake headset"};
  };
  // Alerts go to a file the tests read, never to the desktop.
  if (const auto file = Env("TINTO_TEST_ALERTS"); !file.empty()) {
    services.notify = [path = file](const tinto::app::Alert& alert) {
      std::ofstream out(path, std::ios::app | std::ios::binary);
      out << alert.title << '|' << alert.body << '\n';
    };
  }
  return services;
}

}  // namespace tinto::testsupport

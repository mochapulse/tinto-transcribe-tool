#pragma once
// Runner interface: one candidate model that either transcribes or diarizes a WAV file.
// Real runners (whisper.cpp, sherpa-onnx) implement this interface in later tasks; the
// FakeRunner here keeps the harness testable without any model.

#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "bench/metrics.hpp"

namespace tinto::bench {

enum class Task { kTranscribe, kDiarize };
const char* TaskName(Task task);

struct Segment {
  double start = 0;
  double end = 0;
  std::string text;
};

struct TranscribeOutput {
  std::string text;
  std::vector<Segment> segments;
};

struct ModelInfo {
  std::string id;    // stable identifier, e.g. "whisper.cpp/ggml-small-q5_1"
  std::string file;  // path of the weights file (hashed for the run record); may be empty
  std::int64_t size_bytes = 0;  // model size on disk
};

// Thrown by Runner::Load() when the model cannot fit the machine, so that it is recorded as
// `does-not-fit` before anything is loaded instead of crashing the process.
class DoesNotFit : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class Runner {
 public:
  virtual ~Runner() = default;
  virtual std::string Name() const = 0;
  virtual Task GetTask() const = 0;
  virtual ModelInfo Model() const = 0;
  // Settings that influence the result (threads, beam size, ...), recorded with the run.
  virtual std::map<std::string, std::string> Settings() const { return {}; }
  virtual void Load() = 0;
  virtual TranscribeOutput Transcribe(const std::string& wav_path);
  virtual std::vector<SpeakerTurn> Diarize(const std::string& wav_path);
};

struct FakeSpec {
  Task task = Task::kTranscribe;
  std::string name = "fake";
  ModelInfo model{"fake/model", "", 0};
  TranscribeOutput transcript;
  std::vector<SpeakerTurn> turns;
  int load_delay_ms = 0;
  int run_delay_ms = 0;
  bool fail_on_load = false;
  std::string does_not_fit_reason;  // non-empty: Load() throws DoesNotFit with this reason
};

class FakeRunner : public Runner {
 public:
  explicit FakeRunner(FakeSpec spec) : spec_(std::move(spec)) {}
  std::string Name() const override { return spec_.name; }
  Task GetTask() const override { return spec_.task; }
  ModelInfo Model() const override { return spec_.model; }
  std::map<std::string, std::string> Settings() const override { return {{"fake", "true"}}; }
  void Load() override;
  TranscribeOutput Transcribe(const std::string& wav_path) override;
  std::vector<SpeakerTurn> Diarize(const std::string& wav_path) override;

 private:
  FakeSpec spec_;
};

struct Measurement {
  std::vector<std::pair<std::int64_t, int>> gpu_utilization;
  bool ok = false;
  bool does_not_fit = false;  // Load() refused the model (DoesNotFit); `error` holds the reason
  std::string error;
  double audio_sec = 0;
  double load_sec = 0;
  double wall_sec = 0;  // transcribe/diarize time only; load time is separate
  std::int64_t free_ram_bytes = 0;  // available RAM before the model was loaded
  std::int64_t peak_ram_bytes = 0;
  bool vram_available = false;
  std::int64_t free_vram_mb = 0;  // free VRAM before the model was loaded
  std::int64_t peak_vram_mb = 0;  // growth of used VRAM during load + run
  TranscribeOutput transcript;
  std::vector<SpeakerTurn> turns;
};

// Loads the model and runs it once on `wav_path`, sampling time and peak RAM/VRAM.
// Exceptions from the runner are captured in `error`; they never escape.
Measurement Measure(Runner& runner, const std::string& wav_path);

}  // namespace tinto::bench

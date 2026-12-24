// The record pipeline with a fake capture and gate: the live signal shows both sources, and
// audio.wav and timemap.json do not depend on whether it is published.
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "tinto/app/live_signal.hpp"
#include "tinto/job_store.hpp"
#include "tinto/pipeline.hpp"

namespace fs = std::filesystem;
namespace {
int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

using Clock = tinto::AudioMixer::Clock;
constexpr std::size_t kBlock = 160;
constexpr std::size_t kBlocks = 200;  // 2 s per source

// Delivers both sources during Start, on a timeline fixed by the test. The microphone is silent
// for the first second, which the gate drops and the live signal must still show.
class FakeCapture : public tinto::ICapture {
 public:
  FakeCapture(Clock::time_point epoch, std::function<void()> probe)
      : epoch_(epoch), probe_(std::move(probe)) {}
  bool Start(tinto::CaptureSelection, const std::string&, Callback cb) override {
    const std::vector<float> silence(kBlock, 0.0f), mic(kBlock, 0.25f), system(kBlock, -0.5f);
    for (std::size_t b = 0; b < kBlocks; ++b) {
      const auto end = epoch_ + std::chrono::milliseconds(10 * (b + 1));
      cb({(b < kBlocks / 2 ? silence : mic).data(), kBlock, 16000, 1, tinto::AudioSource::kInput,
          end});
      cb({system.data(), kBlock, 16000, 1, tinto::AudioSource::kSystem, end});
    }
    return true;
  }
  void Refresh() override { probe_(); }  // runs while recording
  void Stop() override {}

 private:
  Clock::time_point epoch_;
  std::function<void()> probe_;
};

// Keeps every non-silent stretch as one segment.
class NonZeroGate : public tinto::IGate {
 public:
  void Feed(const float* s, std::size_t n) override {
    for (std::size_t i = 0; i < n; ++i, ++position_) {
      if (s[i] == 0) continue;
      if (segment_.samples.empty()) segment_.start_sec = position_ / 16000.0;
      segment_.samples.push_back(s[i]);
    }
  }
  std::vector<tinto::SpeechSegment> Drain(bool final) override {
    if (!final || segment_.samples.empty()) return {};
    segment_.end_sec = segment_.start_sec + segment_.samples.size() / 16000.0;
    return {std::move(segment_)};
  }
  double StableThrough() const override { return 0; }

 private:
  std::size_t position_ = 0;
  tinto::SpeechSegment segment_{};
};

std::string Bytes(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Output {
  std::string wav, timemap;
};

// Record one job. `prepare` sets up the live signal for it; `probe` runs during recording.
Output Record(const std::function<void(tinto::Pipeline&, const std::string&)>& prepare,
              const std::function<void(const std::string&)>& probe) {
  tinto::Job job;
  Check(tinto::jobs::CreateJob(job), "create job");
  const auto epoch = Clock::now() - std::chrono::seconds(10);
  tinto::Pipeline pipeline(tinto::DefaultConfig(), {});
  pipeline.SetJobId(job.id);
  pipeline.SetCapture(std::make_unique<FakeCapture>(epoch, [&] { probe(job.id); }));
  pipeline.SetGate(std::make_unique<NonZeroGate>());
  pipeline.SetSessionStart(epoch, 1'700'000'000'000);
  prepare(pipeline, job.id);
  Check(pipeline.Start(), "start");
  int polls = 0;
  pipeline.Run([&] { return polls++ > 0; }, [] { return false; });
  const auto loaded = tinto::jobs::LoadJob(job.id);
  Check(loaded && loaded->record.state == tinto::JobState::kComplete, "record stage complete");
  return {Bytes(tinto::jobs::JobDir(job.id) / "audio.wav"),
          Bytes(tinto::jobs::JobDir(job.id) / "timemap.json")};
}

// Both sources as the recorder published them, silence included.
void CheckSignal(const tinto::live::Reader& reader) {
  std::vector<float> out(tinto::live::kRingFrames);
  auto s = reader.Read(tinto::live::Source::kMicrophone, out.data(), out.size());
  Check(s.count == kBlock * kBlocks && out[0] == 0.0f && out[s.count - 1] == 0.25f,
        "microphone signal, including its silence");
  s = reader.Read(tinto::live::Source::kSystem, out.data(), out.size());
  Check(s.count == kBlock * kBlocks && out[0] == -0.5f && out[s.count - 1] == -0.5f,
        "system signal");
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  std::error_code ec;
  fs::remove_all(argv[1], ec);
  fs::create_directories(argv[1]);
#ifdef _WIN32
  _putenv_s("TINTO_HOME", argv[1]);
#else
  setenv("TINTO_HOME", argv[1], 1);
#endif
  using namespace tinto;

  // Baseline: the mapping cannot be created (it is taken here; elsewhere there is none).
  std::unique_ptr<live::Writer> squatter;
  const auto baseline = Record(
      [&](Pipeline&, const std::string& id) { squatter = live::Writer::Create(id); },
      [](const std::string&) {});
  Check(baseline.wav.size() > 44 && !baseline.timemap.empty(), "baseline recorded speech");

  // Published into memory owned by the test.
  auto region = std::make_unique<live::Region>();
  bool probed = false;
  const auto published = Record(
      [&](Pipeline& p, const std::string&) { p.SetSignal(std::make_unique<live::Writer>(*region)); },
      [&](const std::string&) {
        CheckSignal(live::Reader(*region));
        probed = true;
      });
  Check(probed, "the signal was read while recording");
  Check(published.wav == baseline.wav, "audio.wav is byte-identical");
  Check(published.timemap == baseline.timemap, "timemap.json is byte-identical");
  float sample = 0;
  Check(live::Reader(*region).Read(live::Source::kSystem, &sample, 1).count == 0,
        "flat after recording stops");

#ifdef _WIN32
  // The pipeline's own mapping, opened by job ID as a viewer does.
  std::unique_ptr<live::Reader> viewer;
  const auto mapped = Record([](Pipeline&, const std::string&) {},
                             [&](const std::string& id) {
                               viewer = live::Reader::Open(id);
                               Check(viewer != nullptr, "the recorder published its mapping");
                               if (viewer) CheckSignal(*viewer);
                             });
  Check(mapped.wav == baseline.wav && mapped.timemap == baseline.timemap,
        "output unchanged with the mapping");
  Check(viewer && viewer->Read(live::Source::kSystem, &sample, 1).count == 0,
        "a viewer goes flat when recording stops");
#endif

  if (failures) return 1;
  std::cout << "record-signal: ok\n";
  return 0;
}

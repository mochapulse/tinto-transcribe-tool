#include "bench/runner.hpp"

#include <chrono>
#include <thread>

#include "bench/sampler.hpp"

namespace tinto::bench {

const char* TaskName(Task task) { return task == Task::kTranscribe ? "transcribe" : "diarize"; }

TranscribeOutput Runner::Transcribe(const std::string&) {
  throw std::logic_error(Name() + " does not transcribe");
}

std::vector<SpeakerTurn> Runner::Diarize(const std::string&) {
  throw std::logic_error(Name() + " does not diarize");
}

void FakeRunner::Load() {
  if (spec_.load_delay_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(spec_.load_delay_ms));
  if (!spec_.does_not_fit_reason.empty()) throw DoesNotFit(spec_.does_not_fit_reason);
  if (spec_.fail_on_load) throw std::runtime_error("fake load failure");
}

TranscribeOutput FakeRunner::Transcribe(const std::string& wav_path) {
  if (spec_.task != Task::kTranscribe) return Runner::Transcribe(wav_path);
  if (spec_.run_delay_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(spec_.run_delay_ms));
  return spec_.transcript;
}

std::vector<SpeakerTurn> FakeRunner::Diarize(const std::string& wav_path) {
  if (spec_.task != Task::kDiarize) return Runner::Diarize(wav_path);
  if (spec_.run_delay_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(spec_.run_delay_ms));
  return spec_.turns;
}

Measurement Measure(Runner& runner, const std::string& wav_path) {
  using Clock = std::chrono::steady_clock;
  Measurement m;
  m.audio_sec = WavDurationSec(wav_path);
  if (m.audio_sec < 0) {
    m.error = "cannot read WAV duration: " + wav_path;
    return m;
  }
  m.free_ram_bytes = FreeRamBytes();
  const VramInfo vram_before = QueryVram();
  m.vram_available = vram_before.available;
  m.free_vram_mb = vram_before.free_mb;

  PeakSampler sampler;
  sampler.Start();
  try {
    const auto t0 = Clock::now();
    runner.Load();
    const auto t1 = Clock::now();
    if (runner.GetTask() == Task::kTranscribe) {
      m.transcript = runner.Transcribe(wav_path);
    } else {
      m.turns = runner.Diarize(wav_path);
    }
    const auto t2 = Clock::now();
    m.load_sec = std::chrono::duration<double>(t1 - t0).count();
    m.wall_sec = std::chrono::duration<double>(t2 - t1).count();
    m.ok = true;
  } catch (const DoesNotFit& e) {
    m.does_not_fit = true;
    m.error = e.what();
  } catch (const std::exception& e) {
    m.error = e.what();
  }
  sampler.Stop();
  for (const auto& sample : sampler.GpuSamples()) m.gpu_utilization.emplace_back(sample.elapsed_ms, sample.percent);
  m.peak_ram_bytes = sampler.PeakRssBytes();
  m.peak_vram_mb = sampler.PeakVramGrowthMb();
  return m;
}

}  // namespace tinto::bench

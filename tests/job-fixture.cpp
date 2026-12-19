// Test helper: creates a job through the core API, with no microphone and no
// models. Usage: job-fixture <tinto-home> <seconds> [complete|pending]
// Writes <seconds> of speech-like audio into audio.wav, commits the watermark,
// leaves the record stage `complete` (default) or `pending` (audio only), and
// prints the job ID on stdout.
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "tinto/job.hpp"
#include "tinto/job_store.hpp"
#include "tinto/storage.hpp"

int main(int argc, char** argv) {
  if (argc < 3) return 2;
#ifdef _WIN32
  _putenv_s("TINTO_HOME", argv[1]);
#else
  setenv("TINTO_HOME", argv[1], 1);
#endif
  const int seconds = std::atoi(argv[2]);
  const bool complete = argc < 4 || std::string(argv[3]) == "complete";
  if (seconds < 1) return 2;

  tinto::Job job;
  if (!tinto::jobs::CreateJob(job)) return 1;
  constexpr std::uint32_t kRate = 16000;
  std::vector<float> samples(static_cast<std::size_t>(seconds) * kRate);
  for (std::size_t i = 0; i < samples.size(); ++i) {
    samples[i] = 0.1f * static_cast<float>((i * 7) % 13) / 13.0f;
  }
  tinto::WavWriter wav;
  if (!wav.Open((tinto::jobs::JobDir(job.id) / "audio.wav").string(), kRate, 1)) return 1;
  wav.Write(samples.data(), samples.size());
  wav.Commit();
  wav.Close();

  auto loaded = tinto::jobs::LoadJob(job.id);
  if (!loaded) return 1;
  loaded->committed_frames = samples.size();
  if (complete) {
    tinto::TransitionStage(*loaded, tinto::Stage::kRecord, tinto::JobState::kRunning);
    tinto::TransitionStage(*loaded, tinto::Stage::kRecord, tinto::JobState::kComplete);
  }
  if (!tinto::jobs::SaveJob(*loaded)) return 1;
  std::cout << job.id << "\n";
  return 0;
}

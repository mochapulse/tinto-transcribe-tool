// Builds a job from an audio file without recording it.
#include "tinto/app/audio_import.hpp"

#include <exception>

#include "tinto/capture.hpp"
#include "tinto/job.hpp"
#include "tinto/job_name.hpp"
#include "tinto/job_store.hpp"
#include "tinto/paths.hpp"
#include "tinto/storage.hpp"

namespace tinto::app {

ImportResult ImportAudio(const ImportRequest& request) {
  ImportResult result;
  const auto fail = [&](std::string message) {
    result.outcome = Failure("make-job: " + std::move(message));
    return result;
  };
  std::vector<float> samples;
  try {
    samples = tinto::ReadMonoWav(request.wav);
  } catch (const std::exception& e) {
    return fail(std::string(e.what()) + ": " + request.wav.string());
  }
  tinto::paths::ensure_layout();
  tinto::Job job;
  job.name = tinto::jobs::ReserveDefaultJobName().value_or("");
  if (!tinto::jobs::CreateJob(job)) return fail("cannot create a job");
  tinto::WavWriter wav;
  if (!wav.Open((tinto::jobs::JobDir(job.id) / "audio.wav").string(), tinto::kCaptureSampleRate, 1)) {
    return fail("cannot write the job audio");
  }
  wav.Write(samples.data(), samples.size());
  wav.Commit();
  wav.Close();

  auto loaded = tinto::jobs::LoadJob(job.id);
  if (!loaded) return fail("cannot reload the new job");
  loaded->committed_frames = samples.size();
  if (request.complete) {
    tinto::TransitionStage(*loaded, tinto::Stage::kRecord, tinto::JobState::kRunning);
    tinto::TransitionStage(*loaded, tinto::Stage::kRecord, tinto::JobState::kComplete);
  }
  if (!tinto::jobs::SaveJob(*loaded)) return fail("cannot save the new job");
  result.job_id = job.id;
  result.seconds = static_cast<double>(samples.size()) / tinto::kCaptureSampleRate;
  return result;
}

}  // namespace tinto::app

#include "tinto/job_recorder.hpp"

#include <cmath>
#include <utility>

#include "tinto/capture.hpp"

namespace tinto {

namespace fs = std::filesystem;

JobRecorder::JobRecorder(std::string job_id, std::int64_t session_start_utc_ms)
    : id_(std::move(job_id)), map_(kCaptureSampleRate, session_start_utc_ms) {}

JobRecorder::~JobRecorder() { Close(JobState::kPaused); }

bool JobRecorder::UpdateJob(const std::function<bool(Job&)>& edit) {
  std::lock_guard<std::mutex> guard(job_mutex_);
  auto job = jobs::LoadJob(id_);
  if (!job) return false;
  if (!edit(*job)) return false;
  return jobs::SaveJob(*job);
}

bool JobRecorder::Open() {
  if (open_) return true;
  lock_ = jobs::StageLock::TryAcquire(id_, Stage::kRecord);
  if (!lock_) {
    error_ = "record stage of job " + id_ + " is locked or the job is missing";
    return false;
  }
  if (!UpdateJob([](Job& j) {
        return TransitionStage(j, Stage::kRecord, JobState::kRunning);
      })) {
    error_ = "record stage of job " + id_ + " cannot start";
    lock_.reset();
    return false;
  }
  if (!wav_.Open((jobs::JobDir(id_) / "audio.wav").string(), kCaptureSampleRate, 1) ||
      !WriteTimeMap()) {
    error_ = "cannot create audio.wav or timemap.json in job " + id_;
    wav_.Close();
    UpdateJob([&](Job& j) {
      return TransitionStage(j, Stage::kRecord, JobState::kFailed, error_);
    });
    lock_.reset();
    return false;
  }
  open_ = true;
  last_commit_ = std::chrono::steady_clock::now();
  Commit();  // a valid empty WAV and watermark 0 from the first moment
  return true;
}

bool JobRecorder::AddSegment(const SpeechSegment& segment) {
  if (!open_ || segment.samples.empty()) return open_;
  const auto session_frame = static_cast<std::uint64_t>(
      std::llround(segment.start_sec * kCaptureSampleRate));
  // Write first: the map must not describe frames that are not in the WAV.
  if (!wav_.Write(segment.samples.data(), segment.samples.size())) {
    error_ = "audio.wav write failed";
    return false;
  }
  if (!map_.AddChunk(session_frame, segment.samples.size())) {
    // Overlapping timeline (should not happen): place it right after the previous chunk.
    const auto& chunks = map_.chunks();
    const auto next = chunks.empty() ? 0 : chunks.back().session_frame + chunks.back().frames;
    map_.AddChunk(next, segment.samples.size());
  }
  return true;
}

bool JobRecorder::Tick(std::chrono::steady_clock::time_point now) {
  if (!open_ || wav_.frames() == committed_) return true;
  if (now - last_commit_ < interval_) return true;
  last_commit_ = now;
  return Commit();
}

bool JobRecorder::WriteTimeMap() {
  return jobs::WriteFileAtomic(jobs::JobDir(id_) / "timemap.json", ToJson(map_));
}

bool JobRecorder::Commit() {
  if (!open_) return false;
  if (!wav_.Commit()) {
    error_ = "audio.wav commit failed";
    return false;
  }
  const std::uint64_t frames = wav_.frames();
  if (!WriteTimeMap()) {
    error_ = "timemap.json write failed";
    return false;
  }
  if (!UpdateJob([&](Job& j) {
        j.committed_frames = frames;
        return true;
      })) {
    error_ = "job.json update failed";
    return false;
  }
  committed_ = frames;
  return true;
}

void JobRecorder::Close(JobState final_state, const std::string& error) {
  if (closed_) return;
  closed_ = true;
  if (!open_) {
    if (lock_) lock_.reset();
    if (final_state == JobState::kFailed) {
      UpdateJob([&](Job& j) {
        return TransitionStage(j, Stage::kRecord, JobState::kFailed, error);
      });
    }
    return;
  }
  const bool committed = Commit();
  wav_.Close();
  open_ = false;
  JobState state = final_state;
  std::string message = error;
  if (!committed && state == JobState::kComplete) {
    state = JobState::kFailed;
    message = error_;
  }
  UpdateJob([&](Job& j) {
    return TransitionStage(j, Stage::kRecord, state, message);
  });
  lock_.reset();
}

}  // namespace tinto

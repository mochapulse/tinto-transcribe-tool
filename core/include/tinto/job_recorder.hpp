#pragma once

#include <chrono>
#include <functional>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "tinto/gate.hpp"
#include "tinto/job.hpp"
#include "tinto/job_store.hpp"
#include "tinto/storage.hpp"
#include "tinto/timemap.hpp"

// The record stage of a staged job: appends the speech chunks that pass the VAD
// gate to <job>/audio.wav (16 kHz mono, silence removed), keeps <job>/timemap.json
// (WAV offset -> wall-clock UTC) and publishes the committed-frames watermark in
// job.json. A reader may use audio.wav up to `committed_frames` while it grows.
namespace tinto {

class JobRecorder {
 public:
  // `session_start_utc_ms` is the wall-clock time of capture-timeline second 0.
  JobRecorder(std::string job_id, std::int64_t session_start_utc_ms);
  ~JobRecorder();
  JobRecorder(const JobRecorder&) = delete;
  JobRecorder& operator=(const JobRecorder&) = delete;

  // Take the record stage lock, open audio.wav, write an empty timemap.json and
  // move the record stage pending/failed/paused -> running. False (with `error()`
  // set) when the job is missing, the stage is locked or cannot start, or a file
  // cannot be created.
  bool Open();

  // Append one speech segment (its start_sec is on the capture timeline).
  bool AddSegment(const SpeechSegment& segment);

  // Commit when at least `interval` passed since the last commit and something
  // new was written. Returns true when nothing was due or the commit succeeded.
  bool Tick(std::chrono::steady_clock::time_point now);

  // Flush the WAV, patch its header, rewrite timemap.json, then publish the
  // watermark (in that order, so the watermark never exceeds what is on disk).
  bool Commit();

  // Final commit, close the WAV, set the record stage to `final_state`
  // (kComplete, kPaused or kFailed; `error` is kept for kFailed) and release the
  // lock. Idempotent.
  void Close(JobState final_state, const std::string& error = "");

  void set_commit_interval(std::chrono::milliseconds interval) { interval_ = interval; }
  std::uint64_t committed_frames() const { return committed_; }
  const std::string& error() const { return error_; }

 private:
  // All job.json writes of this worker go through here: reload, modify, save,
  // under one mutex, so other stages' fields are never clobbered.
  bool UpdateJob(const std::function<bool(Job&)>& edit);
  bool WriteTimeMap();

  std::string id_;
  TimeMap map_;
  WavWriter wav_;
  std::unique_ptr<jobs::StageLock> lock_;
  std::mutex job_mutex_;
  std::chrono::milliseconds interval_{1000};
  std::chrono::steady_clock::time_point last_commit_{};
  std::uint64_t committed_ = 0;
  bool open_ = false;
  bool closed_ = false;
  std::string error_;
};

}  // namespace tinto

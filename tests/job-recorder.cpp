// Record stage test: a deterministic energy gate over a synthetic signal with
// known silences replaces capture + whisper VAD, so no microphone or model is
// needed. Checks the time map, the committed-frames watermark and the WAV header
// while the file is still growing.
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "tinto/capture.hpp"
#include "tinto/job_recorder.hpp"
#include "tinto/job_store.hpp"
#include "tinto/storage.hpp"
#include "tinto/timemap.hpp"

namespace fs = std::filesystem;
namespace {
int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}
void SetHome(const std::string& dir) {
#ifdef _WIN32
  _putenv_s("TINTO_HOME", dir.c_str());
#else
  setenv("TINTO_HOME", dir.c_str(), 1);
#endif
}

constexpr std::size_t kVadFrame = 512;  // 32 ms at 16 kHz

// Deterministic gate: a 512-sample frame is speech when its peak exceeds 0.1;
// a segment closes after 2 silent frames or on the final drain.
class EnergyGate : public tinto::IGate {
 public:
  void Feed(const float* s, std::size_t n) override {
    for (std::size_t i = 0; i < n; ++i) {
      cur_.push_back(s[i]);
      if (cur_.size() == kVadFrame) EndFrame();
    }
  }
  std::vector<tinto::SpeechSegment> Drain(bool final) override {
    if (final && !cur_.empty()) {
      cur_.resize(kVadFrame, 0.0f);
      EndFrame();
    }
    if (final) CloseSegment();
    auto out = std::move(ready_);
    ready_.clear();
    return out;
  }
  double StableThrough() const override { return 0; }

 private:
  void EndFrame() {
    float peak = 0;
    for (float v : cur_) peak = std::max(peak, std::fabs(v));
    if (peak > 0.1f) {
      if (seg_.empty()) seg_start_ = frame_index_;
      seg_.insert(seg_.end(), cur_.begin(), cur_.end());
      silent_ = 0;
    } else if (!seg_.empty() && ++silent_ >= 2) {
      CloseSegment();
    }
    cur_.clear();
    ++frame_index_;
  }
  void CloseSegment() {
    if (seg_.empty()) return;
    tinto::SpeechSegment s;
    s.start_sec = static_cast<double>(seg_start_ * kVadFrame) / 16000.0;
    s.end_sec = s.start_sec + static_cast<double>(seg_.size()) / 16000.0;
    s.samples = std::move(seg_);
    ready_.push_back(std::move(s));
    seg_.clear();
    silent_ = 0;
  }
  std::vector<float> cur_, seg_;
  std::vector<tinto::SpeechSegment> ready_;
  std::size_t frame_index_ = 0, seg_start_ = 0;
  int silent_ = 0;
};

// WAV frames visible to a reader right now, from the header (not the file size).
bool HeaderFrames(const fs::path& p, std::uint64_t& frames, std::uint64_t& file_bytes) {
  std::ifstream in(p, std::ios::binary);
  std::string h(44, '\0');
  if (!in.read(h.data(), 44)) return false;
  file_bytes = fs::file_size(p);
  auto u32 = [&](int o) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(h[o])) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(h[o + 1])) << 8 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(h[o + 2])) << 16 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(h[o + 3])) << 24;
  };
  if (h.compare(0, 4, "RIFF") != 0 || h.compare(8, 4, "WAVE") != 0 ||
      h.compare(12, 4, "fmt ") != 0 || u32(16) != 16 || h.compare(36, 4, "data") != 0) {
    return false;
  }
  if (u32(4) != u32(40) + 36) return false;  // RIFF size consistent with data size
  frames = u32(40) / 4;
  return true;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const fs::path scratch = argv[1];
  std::error_code ec;
  fs::remove_all(scratch, ec);
  fs::create_directories(scratch);
  SetHome(scratch.string());
  using namespace tinto;

  // Signal: speech bursts at known capture times separated by silences.
  struct Burst { double start, len; };
  const std::vector<Burst> bursts = {{1.0, 0.8}, {3.5, 1.2}, {9.0, 0.5}, {9.9, 0.7}, {20.0, 1.0}};
  const double total_sec = 23.0;
  const std::size_t total = static_cast<std::size_t>(total_sec * 16000);
  std::vector<float> signal(total, 0.0f);
  for (const auto& b : bursts) {
    const auto from = static_cast<std::size_t>(b.start * 16000);
    const auto to = from + static_cast<std::size_t>(b.len * 16000);
    for (std::size_t i = from; i < to; ++i) signal[i] = 0.5f * std::sin(i * 0.05f);
  }

  Job job;
  Check(jobs::CreateJob(job), "create job");
  const std::int64_t session_start = 1'700'000'000'123;
  JobRecorder rec(job.id, session_start);
  rec.set_commit_interval(std::chrono::milliseconds(0));
  Check(rec.Open(), "open recorder");

  // Another process owns other fields of job.json: they must survive our updates.
  {
    auto j = jobs::LoadJob(job.id);
    Check(j && j->record.state == JobState::kRunning, "record stage running after open");
    j->transcription_model = "model-x";
    Check(jobs::SaveJob(*j), "foreign field written");
  }
  // The stage lock excludes a second recorder.
  {
    JobRecorder second(job.id, session_start);
    Check(!second.Open(), "second recorder on the same job is refused");
  }

  EnergyGate gate;
  auto now = std::chrono::steady_clock::now();
  std::uint64_t last_mark = 0;
  bool mid_header_ok = true, watermark_ok = true, grew = false;
  for (std::size_t off = 0; off < total; off += 1600) {
    const std::size_t n = std::min<std::size_t>(1600, total - off);
    gate.Feed(signal.data() + off, n);
    for (const auto& seg : gate.Drain(false)) Check(rec.AddSegment(seg), "add segment");
    now += std::chrono::milliseconds(100);
    Check(rec.Tick(now), "tick");

    // Reader view while recording continues.
    auto j = jobs::LoadJob(job.id);
    std::uint64_t hdr = 0, bytes = 0;
    if (!HeaderFrames(jobs::JobDir(job.id) / "audio.wav", hdr, bytes)) mid_header_ok = false;
    if (!j || j->committed_frames > (bytes - 44) / 4 || j->committed_frames != hdr) {
      watermark_ok = false;
    }
    if (j && j->committed_frames > last_mark) { grew = true; last_mark = j->committed_frames; }
    if (j && j->committed_frames > 0) {
      try {
        if (ReadMonoWav(jobs::JobDir(job.id) / "audio.wav").size() != j->committed_frames) {
          mid_header_ok = false;
        }
      } catch (...) { mid_header_ok = false; }
    }
  }
  for (const auto& seg : gate.Drain(true)) Check(rec.AddSegment(seg), "add final segment");
  Check(mid_header_ok, "WAV header valid and readable mid-write");
  Check(watermark_ok, "watermark never exceeds frames on disk and matches the header");
  Check(grew, "watermark advanced during recording");

  rec.Close(JobState::kComplete);
  auto done = jobs::LoadJob(job.id);
  Check(done && done->record.state == JobState::kComplete && done->record.percent == 100.0,
        "record complete after close");
  Check(done && done->transcription_model == "model-x", "foreign job.json field preserved");

  // Time map: offsets reproduce the original wall-clock bursts within one VAD frame.
  std::ifstream tm_in(jobs::JobDir(job.id) / "timemap.json", std::ios::binary);
  std::stringstream buf;
  buf << tm_in.rdbuf();
  const auto map = TimeMapFromJson(buf.str());
  Check(map.has_value(), "timemap.json parses");
  if (map) {
    // Bursts 3 and 4 are 0.4 s apart (12 VAD frames, more than the 2-frame hangover): 5 chunks.
    Check(map->chunks().size() == bursts.size(), "one chunk per burst");
    Check(done && map->total_frames() == done->committed_frames, "map covers the committed WAV");
    const double frame_ms = 32.0 * 1.001;
    for (std::size_t i = 0; i < map->chunks().size() && i < bursts.size(); ++i) {
      const auto utc = map->UtcMsAtWavFrame(map->chunks()[i].wav_frame);
      const double expect = session_start + bursts[i].start * 1000.0;
      Check(utc && std::fabs(*utc - expect) <= frame_ms,
            "chunk " + std::to_string(i) + " wall-clock start within one VAD frame");
      // Chunk length within one VAD frame of the burst length (whole frames are kept).
      Check(std::fabs(map->chunks()[i].frames / 16.0 - bursts[i].len * 1000.0) <= 2 * frame_ms,
            "chunk " + std::to_string(i) + " length");
    }
    // The silent gaps between chunks are reproduced (start rounds down, end rounds up: 2 frames).
    for (std::size_t i = 1; i < map->chunks().size() && i < bursts.size(); ++i) {
      // End of the previous chunk on the wall clock (its start plus its own length).
      const auto prev_start = map->UtcMsAtWavFrame(map->chunks()[i - 1].wav_frame);
      const auto a_end = prev_start ? std::optional<std::int64_t>(*prev_start + map->chunks()[i - 1].frames / 16)
                                    : std::nullopt;
      const auto b = map->UtcMsAtWavFrame(map->chunks()[i].wav_frame);
      const double expected_gap = (bursts[i].start - bursts[i - 1].start - bursts[i - 1].len) * 1000.0;
      Check(a_end && b && std::fabs((*b - *a_end) - expected_gap) <= 2 * frame_ms,
            "gap " + std::to_string(i) + " reproduces the original silence");
    }
    // Silence was removed: WAV is much shorter than the capture.
    Check(map->total_frames() < total / 4, "silence removed from audio.wav");
    // Reverse lookup of a wall-clock time inside burst 2.
    const auto f = map->WavFrameAtUtcMs(session_start + 4000);
    Check(f.has_value(), "wall-clock time inside speech maps to a WAV frame");
    Check(!map->WavFrameAtUtcMs(session_start + 6000).has_value(), "wall-clock time inside removed silence maps to nothing");
  }
  Check(!fs::exists(jobs::JobDir(job.id) / "audio.wav.tmp"), "no temp files left");

  // Pause and failure paths use the T1 state machine.
  {
    Job j2;
    Check(jobs::CreateJob(j2), "create job 2");
    JobRecorder r2(j2.id, session_start);
    Check(r2.Open(), "open job 2");
    r2.Close(JobState::kPaused);
    auto l = jobs::LoadJob(j2.id);
    Check(l && l->record.state == JobState::kPaused, "paused on stop");
    JobRecorder r3(j2.id, session_start);
    Check(r3.Open(), "paused stage can resume");
    r3.Close(JobState::kFailed, "boom");
    l = jobs::LoadJob(j2.id);
    Check(l && l->record.state == JobState::kFailed && l->record.error == "boom", "failed keeps the error");
  }
  Check(!JobRecorder("no-such-job", 0).Open(), "missing job is refused");

  // Lock released after close: the stage can be taken again.
  Check(jobs::StageLock::TryAcquire(job.id, Stage::kRecord) != nullptr, "lock released after close");

  if (failures) return 1;
  std::cout << "job-recorder: ok\n";
  return 0;
}

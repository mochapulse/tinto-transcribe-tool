#include "tinto/transcribe_stage.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

#include "json.hpp"
#include "tinto/capture.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"
#include "tinto/timemap.hpp"
#include "tinto/timestamp.hpp"
#include "tinto/version.hpp"

namespace tinto {

namespace fs = std::filesystem;

namespace {

using json = nlohmann::ordered_json;

constexpr std::uint64_t kWavHeaderBytes = 44;  // canonical header written by WavWriter
constexpr std::uint64_t kBytesPerFrame = 4;    // mono float32
constexpr int kRunFormatVersion = 1;

// ---- SHA-256 ---------------------------------------------------------------

class Sha256 {
 public:
  void Update(const unsigned char* data, std::size_t size) {
    total_ += size;
    while (size > 0) {
      const std::size_t take = std::min<std::size_t>(size, 64 - used_);
      std::memcpy(block_ + used_, data, take);
      used_ += take;
      data += take;
      size -= take;
      if (used_ == 64) {
        Compress();
        used_ = 0;
      }
    }
  }

  std::string Finish() {
    const std::uint64_t bits = total_ * 8;
    const unsigned char pad = 0x80;
    Update(&pad, 1);
    const unsigned char zero = 0;
    while (used_ != 56) Update(&zero, 1);
    unsigned char len[8];
    for (int i = 0; i < 8; ++i) len[i] = static_cast<unsigned char>(bits >> (56 - 8 * i));
    Update(len, 8);
    char out[65];
    for (int i = 0; i < 8; ++i) std::snprintf(out + i * 8, 9, "%08x", h_[i]);
    return out;
  }

 private:
  static std::uint32_t Rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

  void Compress() {
    static const std::uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
        0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
        0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
        0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
        0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
        0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
        0xc67178f2};
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
      w[i] = (static_cast<std::uint32_t>(block_[i * 4]) << 24) |
             (static_cast<std::uint32_t>(block_[i * 4 + 1]) << 16) |
             (static_cast<std::uint32_t>(block_[i * 4 + 2]) << 8) | block_[i * 4 + 3];
    }
    for (int i = 16; i < 64; ++i) {
      const auto s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const auto s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t v[8];
    std::memcpy(v, h_, sizeof(v));
    for (int i = 0; i < 64; ++i) {
      const auto s1 = Rotr(v[4], 6) ^ Rotr(v[4], 11) ^ Rotr(v[4], 25);
      const auto ch = (v[4] & v[5]) ^ (~v[4] & v[6]);
      const auto t1 = v[7] + s1 + ch + k[i] + w[i];
      const auto s0 = Rotr(v[0], 2) ^ Rotr(v[0], 13) ^ Rotr(v[0], 22);
      const auto maj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
      const auto t2 = s0 + maj;
      v[7] = v[6];
      v[6] = v[5];
      v[5] = v[4];
      v[4] = v[3] + t1;
      v[3] = v[2];
      v[2] = v[1];
      v[1] = v[0];
      v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; ++i) h_[i] += v[i];
  }

  std::uint32_t h_[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                         0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  unsigned char block_[64] = {};
  std::size_t used_ = 0;
  std::uint64_t total_ = 0;
};

// ---- WAV access -------------------------------------------------------------

std::uint32_t Le32(const unsigned char* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

// Frames the WAV header declares (what the recorder committed). Empty `error`
// on success. Never trusts bytes beyond the declared data size.
std::uint64_t ReadWavFrames(const fs::path& path, std::string& error) {
  error.clear();
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    error = "audio.wav is missing or unreadable";
    return 0;
  }
  unsigned char h[kWavHeaderBytes];
  in.read(reinterpret_cast<char*>(h), sizeof(h));
  if (in.gcount() != static_cast<std::streamsize>(sizeof(h)) || std::memcmp(h, "RIFF", 4) != 0 ||
      std::memcmp(h + 8, "WAVE", 4) != 0 || std::memcmp(h + 12, "fmt ", 4) != 0 ||
      std::memcmp(h + 36, "data", 4) != 0) {
    error = "audio.wav has an invalid header";
    return 0;
  }
  const auto tag = h[20] | (h[21] << 8);
  const auto channels = h[22] | (h[23] << 8);
  const auto bits = h[34] | (h[35] << 8);
  if (Le32(h + 16) != 16 || tag != 3 || channels != 1 || Le32(h + 24) != kCaptureSampleRate ||
      bits != 32) {
    error = "audio.wav is not 16 kHz mono float32 PCM";
    return 0;
  }
  const std::uint64_t data_bytes = Le32(h + 40);
  std::error_code ec;
  const auto size = fs::file_size(path, ec);
  if (ec || size < kWavHeaderBytes + data_bytes) {
    error = "audio.wav is truncated: its header declares more audio than the file holds";
    return 0;
  }
  return data_bytes / kBytesPerFrame;
}

bool ReadFrames(const fs::path& path, std::uint64_t from, std::uint64_t count,
                std::vector<float>& out) {
  out.assign(static_cast<std::size_t>(count), 0.0f);
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  in.seekg(static_cast<std::streamoff>(kWavHeaderBytes + from * kBytesPerFrame));
  in.read(reinterpret_cast<char*>(out.data()),
          static_cast<std::streamsize>(count * kBytesPerFrame));
  return in.gcount() == static_cast<std::streamsize>(count * kBytesPerFrame);
}

// ---- Run directory ----------------------------------------------------------

// One sentence the model returned inside a window, on the same clocks as its window.
struct Sentence {
  std::uint64_t start_frame = 0;
  std::uint64_t end_frame = 0;
  std::optional<double> session_sec;
  std::optional<std::int64_t> utc_ms;
  std::string local_time;
  std::string text;
};

struct Segment {
  std::uint64_t start_frame = 0;
  std::uint64_t end_frame = 0;
  double wav_sec = 0.0;
  std::optional<double> session_sec;
  std::optional<std::int64_t> utc_ms;
  std::string local_time;  // Preserve the rendered wall time when another process aligns the run.
  std::string text;
  std::vector<Sentence> sentences;  // empty in runs of older versions
};

json SentenceToJson(const Sentence& s) {
  return json{{"start_frame", s.start_frame},
              {"end_frame", s.end_frame},
              {"session_sec", s.session_sec ? json(*s.session_sec) : json(nullptr)},
              {"utc_ms", s.utc_ms ? json(*s.utc_ms) : json(nullptr)},
              {"local_time", s.local_time},
              {"text", s.text}};
}

json SegmentToJson(const Segment& s) {
  json out{{"start_frame", s.start_frame},
              {"end_frame", s.end_frame},
              {"wav_sec", s.wav_sec},
              {"session_sec", s.session_sec ? json(*s.session_sec) : json(nullptr)},
              {"utc_ms", s.utc_ms ? json(*s.utc_ms) : json(nullptr)},
              {"local_time", s.local_time},
              {"text", s.text}};
  if (!s.sentences.empty()) {
    json sentences = json::array();
    for (const auto& sentence : s.sentences) sentences.push_back(SentenceToJson(sentence));
    out["sentences"] = std::move(sentences);
  }
  return out;
}

std::vector<Segment> LoadSegments(const fs::path& file) {
  std::vector<Segment> out;
  std::ifstream in(file, std::ios::binary);
  if (!in) return out;
  std::ostringstream buf;
  buf << in.rdbuf();
  const json doc = json::parse(buf.str(), nullptr, false);
  if (doc.is_discarded() || !doc.is_object() || !doc.contains("segments")) return out;
  for (const auto& j : doc["segments"]) {
    Segment s;
    s.start_frame = j.value("start_frame", 0ull);
    s.end_frame = j.value("end_frame", 0ull);
    s.wav_sec = j.value("wav_sec", 0.0);
    if (j.contains("session_sec") && j["session_sec"].is_number()) s.session_sec = j["session_sec"].get<double>();
    if (j.contains("utc_ms") && j["utc_ms"].is_number_integer()) s.utc_ms = j["utc_ms"].get<std::int64_t>();
    s.local_time = j.value("local_time", std::string());
    s.text = j.value("text", std::string());
    for (const auto& item : j.value("sentences", json::array())) {
      Sentence sentence;
      sentence.start_frame = item.value("start_frame", 0ull);
      sentence.end_frame = item.value("end_frame", 0ull);
      if (item.contains("session_sec") && item["session_sec"].is_number())
        sentence.session_sec = item["session_sec"].get<double>();
      if (item.contains("utc_ms") && item["utc_ms"].is_number_integer())
        sentence.utc_ms = item["utc_ms"].get<std::int64_t>();
      sentence.local_time = item.value("local_time", std::string());
      sentence.text = item.value("text", std::string());
      s.sentences.push_back(std::move(sentence));
    }
    out.push_back(std::move(s));
  }
  return out;
}

std::string MarkdownOf(const std::vector<Segment>& segments) {
  std::ostringstream md;
  md << "# Transcript\n";
  for (const auto& s : segments) {
    md << "\n## " << time::TranscriptTime(s.wav_sec, s.session_sec, s.utc_ms, s.local_time);
    md << "\n\n" << s.text << "\n";
  }
  return md.str();
}

std::string Trim(const std::string& text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = text.find_last_not_of(" \t\r\n");
  return text.substr(first, last - first + 1);
}

std::string Slurp(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  std::ostringstream buf;
  buf << in.rdbuf();
  return buf.str();
}

// Everything the stage keeps about one run.
struct Run {
  std::string id;
  fs::path dir;
  json meta;
  std::vector<Segment> segments;

  bool WriteMeta() const { return jobs::WriteFileAtomic(dir / "run.json", meta.dump(2)); }

  bool WriteOutputs() const {
    json arr = json::array();
    for (const auto& s : segments) arr.push_back(SegmentToJson(s));
    const json doc = {{"version", kRunFormatVersion}, {"segments", arr}};
    return jobs::WriteFileAtomic(dir / "segments.json", doc.dump(2)) &&
           jobs::WriteFileAtomic(dir / "transcript.md", MarkdownOf(segments));
  }
};

struct Checkpoint {
  std::uint64_t frames = 0;
  std::string run;
};

std::optional<Checkpoint> ParseCheckpoint(const std::string& text) {
  if (text.empty()) return std::nullopt;
  const json doc = json::parse(text, nullptr, false);
  if (doc.is_discarded() || !doc.is_object() || !doc.contains("frames") ||
      !doc["frames"].is_number_unsigned() || !doc.contains("run") || !doc["run"].is_string()) {
    return std::nullopt;
  }
  return Checkpoint{doc["frames"].get<std::uint64_t>(), doc["run"].get<std::string>()};
}

std::string CheckpointText(const Checkpoint& c) {
  return json{{"frames", c.frames}, {"run", c.run}}.dump();
}

TranscribeResult Fail(const std::string& job_id, TranscribeResult result,
                      const std::string& error) {
  result.state = JobState::kFailed;
  result.error = error;
  jobs::UpdateJob(job_id, [&](Job& j) {
    if (j.transcribe.state == JobState::kFailed) {
      j.transcribe.error = error;
      return true;
    }
    return TransitionStage(j, Stage::kTranscribe, JobState::kFailed, error);
  });
  return result;
}

}  // namespace

std::string Sha256Prefix(const fs::path& file, std::uint64_t bytes) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return {};
  Sha256 sha;
  std::vector<unsigned char> buf(1 << 16);
  std::uint64_t left = bytes;
  while (left > 0) {
    const auto want = static_cast<std::streamsize>(std::min<std::uint64_t>(left, buf.size()));
    in.read(reinterpret_cast<char*>(buf.data()), want);
    const auto got = in.gcount();
    if (got <= 0) return {};
    sha.Update(buf.data(), static_cast<std::size_t>(got));
    left -= static_cast<std::uint64_t>(got);
  }
  return sha.Finish();
}

double TranscribePercent(std::uint64_t done_frames, std::uint64_t total_frames,
                         bool record_complete, double previous) {
  double percent = 0.0;
  if (record_complete) {
    percent = done_frames >= total_frames
                  ? 100.0
                  : std::min(99.9, 100.0 * static_cast<double>(done_frames) /
                                       static_cast<double>(total_frames));
  } else if (total_frames > 0) {
    percent = std::min(99.0, 100.0 * static_cast<double>(std::min(done_frames, total_frames)) /
                                 static_cast<double>(total_frames));
  }
  return std::max(percent, std::min(previous, 100.0));
}

TranscribeResult RunTranscribeStage(ITranscriber& transcriber, const TranscribeOptions& opt) {
  TranscribeResult result;
  const std::string& id = opt.job_id;
  const std::uint64_t window = std::max<std::uint64_t>(1, opt.window_frames);
  const auto cancelled = [&] { return opt.cancel && opt.cancel(); };

  auto lock = jobs::StageLock::TryAcquire(id, Stage::kTranscribe);
  if (!lock) {
    result.error = "transcribe stage of job " + id + " is locked or the job is missing";
    return result;
  }
  auto job = jobs::LoadJob(id);
  if (!job) {
    result.error = "job " + id + " does not exist or its job.json is invalid";
    return result;
  }
  if (job->transcribe.state == JobState::kComplete) {
    result.state = JobState::kComplete;
    result.percent = 100.0;
    result.backend = job->transcribe.backend;
    if (const auto cp = ParseCheckpoint(job->transcribe.checkpoint)) {
      result.run_id = cp->run;
      result.frames_done = cp->frames;
    }
    return result;
  }
  if (job->audio_deleted) {
    result.state = JobState::kFailed;
    result.error = "the audio of job " + id + " was deleted";
    return result;
  }
  // A stale `running` (crashed process; we hold the lock) is resumed as is.
  if (!jobs::UpdateJob(id, [&](Job& j) {
        if (j.transcribe.state == JobState::kRunning) return true;
        return TransitionStage(j, Stage::kTranscribe, JobState::kRunning);
      })) {
    result.error = "transcribe stage of job " + id + " cannot start";
    return result;
  }

  const fs::path wav = jobs::JobDir(id) / "audio.wav";
  const fs::path transcribe_dir = jobs::JobDir(id) / "transcribe";
  const auto failed = [&](const std::string& message) { return Fail(id, result, message); };

  // ---- Validate the audio at stage start (D13). ----
  std::string wav_error;
  const std::uint64_t header_frames = ReadWavFrames(wav, wav_error);
  if (!wav_error.empty()) return failed(wav_error);
  const std::uint64_t watermark = job->committed_frames;
  const bool complete_at_start = job->record.state == JobState::kComplete;
  if (header_frames < watermark) {
    return failed("audio.wav is corrupt: it holds " + std::to_string(header_frames) +
                  " frames, fewer than the " + std::to_string(watermark) + " committed");
  }
  if (complete_at_start && header_frames != watermark) {
    return failed("audio.wav is corrupt: record is complete with " + std::to_string(watermark) +
                  " frames but the file holds " + std::to_string(header_frames));
  }
  std::string audio_sha;
  if (complete_at_start) {
    audio_sha = Sha256Prefix(wav, kWavHeaderBytes + watermark * kBytesPerFrame);
    if (audio_sha.empty()) return failed("audio.wav cannot be read to compute its checksum");
  }

  // ---- Resume an existing run or start a new one. ----
  Run run;
  std::uint64_t done = 0;
  const auto checkpoint = ParseCheckpoint(job->transcribe.checkpoint);
  if (checkpoint && checkpoint->frames > watermark) {
    return failed("checkpoint (" + std::to_string(checkpoint->frames) +
                  " frames) is past the committed audio (" + std::to_string(watermark) + ")");
  }
  bool resumed = false;
  if (checkpoint) {
    const fs::path dir = transcribe_dir / checkpoint->run;
    const json meta = json::parse(Slurp(dir / "run.json"), nullptr, false);
    if (!meta.is_discarded() && meta.is_object() &&
        meta.contains("model") && meta["model"] == opt.model_id &&
        !(meta.contains("state") && meta["state"] == "complete")) {
      run.id = checkpoint->run;
      run.dir = dir;
      run.meta = meta;
      run.segments = LoadSegments(dir / "segments.json");
      // A window written but not checkpointed (crash in between) is redone.
      run.segments.erase(std::remove_if(run.segments.begin(), run.segments.end(),
                                        [&](const Segment& s) {
                                          return s.start_frame >= checkpoint->frames;
                                        }),
                         run.segments.end());
      // A resumed legacy run is still mutable. Localize its committed UTC-only
      // headings before publishing the rebuilt transcript with its new windows.
      for (auto& segment : run.segments) {
        if (segment.local_time.empty() && segment.utc_ms)
          segment.local_time = time::FormatLocal(*segment.utc_ms);
      }
      done = checkpoint->frames;
      resumed = true;
    }
  }
  if (!resumed) {
    const auto reservation = jobs::ReserveTimestampDirectory(transcribe_dir);
    if (!reservation) return failed("cannot reserve a new run under " + transcribe_dir.string());
    run.id = reservation->id;
    run.dir = transcribe_dir / run.id;
    run.meta = json{{"version", kRunFormatVersion},
                    {"run_id", run.id},
                    {"job_id", id},
                    {"model", opt.model_id},
                    {"settings", opt.settings},
                    {"tinto_version", kVersion},
                    {"started", time::FormatUtc(reservation->utc_ms)},
                    {"finished", nullptr},
                    {"state", "running"},
                    {"audio_sha256", nullptr},
                    {"audio_frames", nullptr}};
  }
  if (!audio_sha.empty()) {
    const auto previous = run.meta["audio_sha256"].is_string()
                              ? run.meta["audio_sha256"].get<std::string>()
                              : std::string();
    if (!previous.empty() && previous != audio_sha) {
      return failed("audio.wav changed since this run started (checksum mismatch)");
    }
    run.meta["audio_sha256"] = audio_sha;
  }
  run.meta["state"] = "running";
  if (!run.WriteMeta() || !run.WriteOutputs() ||
      !jobs::WriteFileAtomic(transcribe_dir / "latest", run.id + "\n")) {
    return failed("cannot write the run files in " + run.dir.string());
  }
  result.run_id = run.id;
  result.frames_done = done;
  if (resumed) result.backend = job->transcribe.backend;
  double percent = job->transcribe.percent;
  const auto publish = [&](double p) {
    percent = p;
    result.percent = p;
    if (opt.on_progress) opt.on_progress(p);
  };
  publish(percent);
  if (!jobs::UpdateJob(id, [&](Job& j) {
        if (!opt.model_id.empty()) j.transcription_model = opt.model_id;
        j.transcribe.backend = result.backend;
        j.transcribe.checkpoint = CheckpointText({done, run.id});
        return true;
      })) {
    return failed("job.json cannot be updated");
  }

  const auto pause = [&] {
    run.meta["state"] = "paused";
    run.WriteMeta();
    jobs::UpdateJob(id, [&](Job& j) {
      return j.transcribe.state == JobState::kPaused ||
             TransitionStage(j, Stage::kTranscribe, JobState::kPaused);
    });
    result.state = JobState::kPaused;
    return result;
  };

  std::vector<float> samples;
  for (;;) {
    if (cancelled()) return pause();
    // Reload every cycle: the watermark and the record state move while we run. A recorder that
    // died is looked for first, so that the watermark read below is its last one.
    const bool interrupted = jobs::RecordInterrupted(id);
    job = jobs::LoadJob(id);
    if (!job) return failed("job.json disappeared or became invalid");
    const std::uint64_t mark = job->committed_frames;
    const bool complete = interrupted || job->record.state == JobState::kComplete;
    const std::uint64_t frames_in_file = ReadWavFrames(wav, wav_error);
    if (!wav_error.empty()) return failed(wav_error);
    if (frames_in_file < mark) {
      return failed("audio.wav is corrupt: it holds " + std::to_string(frames_in_file) +
                    " frames, fewer than the " + std::to_string(mark) + " committed");
    }
    if (done > mark) return failed("the committed watermark moved backwards");

    const std::uint64_t available = mark - done;
    if (available == 0 && complete) break;
    if (available >= window || (complete && available > 0)) {
      const std::uint64_t n = std::min(window, available);  // never past `mark`
      if (!ReadFrames(wav, done, n, samples)) return failed("audio.wav cannot be read");
      Transcript tx;
      try {
        tx = transcriber.Transcribe(samples.data(), samples.size(), kCaptureSampleRate,
                                    [&] { return cancelled(); });
      } catch (const std::exception& e) {
        return failed(std::string("transcription failed: ") + e.what());
      }
      if (tx.interrupted) return pause();  // window not committed

      const std::string text = Trim(tx.text);
      if (!text.empty()) {
        Segment s;
        s.start_frame = done;
        s.end_frame = done + n;
        s.wav_sec = static_cast<double>(done) / kCaptureSampleRate;
        // The time map is written before the watermark covering it.
        const auto map = TimeMapFromJson(Slurp(jobs::JobDir(id) / "timemap.json"));
        if (map) {
          s.session_sec = map->SessionSecondsAtWavFrame(done);
          s.utc_ms = map->UtcMsAtWavFrame(done);
          if (s.utc_ms) s.local_time = time::FormatLocal(*s.utc_ms);
        }
        s.text = text;
        // Sentence times are relative to the window, which is a slice of audio.wav.
        const auto frame_at = [&](double seconds) {
          const double frame = std::round(seconds * kCaptureSampleRate);
          return done + static_cast<std::uint64_t>(
                            std::clamp(frame, 0.0, static_cast<double>(n)));
        };
        for (const auto& token : tx.tokens) {
          Sentence sentence;
          sentence.text = Trim(token.text);
          if (sentence.text.empty()) continue;
          sentence.start_frame = frame_at(token.start_sec);
          sentence.end_frame = std::max(sentence.start_frame, frame_at(token.end_sec));
          if (map) {
            sentence.session_sec = map->SessionSecondsAtWavFrame(sentence.start_frame);
            sentence.utc_ms = map->UtcMsAtWavFrame(sentence.start_frame);
            if (sentence.utc_ms) sentence.local_time = time::FormatLocal(*sentence.utc_ms);
          }
          s.sentences.push_back(std::move(sentence));
        }
        run.segments.push_back(std::move(s));
      }
      done += n;
      // Partial transcript first, then the checkpoint that vouches for it.
      if (!run.WriteOutputs()) return failed("cannot write the transcript in " + run.dir.string());
      // 100 is reserved for the finished stage (complete state written below).
      const double next = std::min(TranscribePercent(done, mark, complete, percent), 99.9);
      if (!jobs::UpdateJob(id, [&](Job& j) {
            j.transcribe.checkpoint = CheckpointText({done, run.id});
            j.transcribe.percent = next;
            j.transcribe.backend = tx.backend;
            return true;
          })) {
        return failed("job.json cannot be updated");
      }
      result.frames_done = done;
      result.backend = std::move(tx.backend);
      publish(next);
      continue;
    }
    if (job->record.state == JobState::kFailed) {
      return failed("record stage failed: " + job->record.error);
    }
    if (job->record.state == JobState::kPaused) return pause();
    std::this_thread::sleep_for(opt.poll_interval);
  }

  // Every frame of a complete record is consumed.
  const std::string final_sha = Sha256Prefix(wav, kWavHeaderBytes + done * kBytesPerFrame);
  if (final_sha.empty()) return failed("audio.wav cannot be read to compute its checksum");
  if (!audio_sha.empty() && audio_sha != final_sha) {
    return failed("audio.wav changed during transcription (checksum mismatch)");
  }
  run.meta["audio_sha256"] = final_sha;
  run.meta["audio_frames"] = done;
  run.meta["state"] = "complete";
  run.meta["finished"] = time::FormatUtc(time::NowMs());
  if (!run.WriteOutputs() || !run.WriteMeta()) {
    return failed("cannot write the run files in " + run.dir.string());
  }
  if (!jobs::UpdateJob(id, [&](Job& j) {
        j.transcribe.checkpoint = CheckpointText({done, run.id});
        return TransitionStage(j, Stage::kTranscribe, JobState::kComplete);
      })) {
    return failed("job.json cannot be updated");
  }
  publish(100.0);
  result.state = JobState::kComplete;
  return result;
}

}  // namespace tinto

#include "tinto/diarize_stage.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <system_error>

#include "json.hpp"
#include "tinto/capture.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"
#include "tinto/storage.hpp"
#include "tinto/timestamp.hpp"
#include "tinto/version.hpp"

namespace tinto {

namespace fs = std::filesystem;
using json = nlohmann::ordered_json;

std::vector<SpeakerTurn> IDiarizer::Process(const std::vector<float>&, std::uint64_t,
                                            std::uint64_t, std::string&) {
  throw std::runtime_error("this diarizer is not incremental");
}

namespace {

// ---- SHA-256 -------------------------------------------------------------

class Sha256 {
 public:
  void Update(const void* data, std::size_t n) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    total_ += n;
    while (n > 0) {
      const std::size_t take = std::min<std::size_t>(64 - fill_, n);
      std::memcpy(buf_.data() + fill_, p, take);
      fill_ += take;
      p += take;
      n -= take;
      if (fill_ == 64) {
        Block(buf_.data());
        fill_ = 0;
      }
    }
  }
  std::string Hex() {
    const std::uint64_t bits = total_ * 8;
    const std::uint8_t pad = 0x80;
    Update(&pad, 1);
    const std::uint8_t zero = 0;
    while (fill_ != 56) Update(&zero, 1);
    std::uint8_t len[8];
    for (int i = 0; i < 8; ++i) len[i] = static_cast<std::uint8_t>(bits >> (56 - 8 * i));
    Update(len, 8);
    char out[65];
    for (int i = 0; i < 8; ++i) std::snprintf(out + 8 * i, 9, "%08x", h_[i]);
    return std::string(out, 64);
  }

 private:
  static std::uint32_t Rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
  void Block(const std::uint8_t* p) {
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
      w[i] = (std::uint32_t{p[4 * i]} << 24) | (std::uint32_t{p[4 * i + 1]} << 16) |
             (std::uint32_t{p[4 * i + 2]} << 8) | std::uint32_t{p[4 * i + 3]};
    }
    for (int i = 16; i < 64; ++i) {
      const auto s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const auto s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    auto a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
    for (int i = 0; i < 64; ++i) {
      const auto s1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
      const auto t1 = h + s1 + ((e & f) ^ (~e & g)) + k[i] + w[i];
      const auto s0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
      const auto t2 = s0 + ((a & b) ^ (a & c) ^ (b & c));
      h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h_[0] += a; h_[1] += b; h_[2] += c; h_[3] += d;
    h_[4] += e; h_[5] += f; h_[6] += g; h_[7] += h;
  }

  std::uint32_t h_[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                         0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::array<std::uint8_t, 64> buf_{};
  std::size_t fill_ = 0;
  std::uint64_t total_ = 0;
};

// ---- helpers -------------------------------------------------------------

std::optional<std::string> ReadText(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::uint32_t Le32(const unsigned char* p) {
  return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) | (std::uint32_t{p[2]} << 16) |
         (std::uint32_t{p[3]} << 24);
}
std::uint16_t Le16(const unsigned char* p) {
  return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

bool FileSha256(const fs::path& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  Sha256 sha;
  std::vector<char> buf(1 << 20);
  while (in) {
    in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    sha.Update(buf.data(), static_cast<std::size_t>(in.gcount()));
  }
  if (in.bad()) return false;
  out = sha.Hex();
  return true;
}

fs::path RunDir(const std::string& job, const std::string& run) {
  return DiarizeDir(job) / run;
}

json TurnsJson(const std::vector<SpeakerTurn>& turns) {
  json list = json::array();
  for (const auto& t : turns) {
    list.push_back({{"start", t.start_sec}, {"end", t.end_sec}, {"cluster", t.cluster}});
  }
  return list;
}

bool TurnsFromList(const json& list, std::vector<SpeakerTurn>& out) {
  if (!list.is_array()) return false;
  for (const auto& item : list) {
    if (!item.is_object() || !item.contains("start") || !item.contains("end") ||
        !item.contains("cluster") || !item["start"].is_number() || !item["end"].is_number() ||
        !item["cluster"].is_number_integer()) {
      return false;
    }
    out.push_back({item["start"].get<double>(), item["end"].get<double>(),
                   item["cluster"].get<int>()});
  }
  return true;
}

// Resume marker of one run, kept next to its output until the run is published.
struct Checkpoint {
  std::string run, model, settings, audio_sha256, started, state;
  std::uint64_t next_frame = 0;
  std::vector<SpeakerTurn> turns;
};

std::string CheckpointJson(const Checkpoint& c) {
  return json{{"run", c.run}, {"model", c.model}, {"settings", c.settings},
              {"audio_sha256", c.audio_sha256}, {"started", c.started}, {"state", c.state},
              {"next_frame", c.next_frame}, {"turns", TurnsJson(c.turns)}}
      .dump(2);
}

std::optional<Checkpoint> CheckpointFromJson(const std::string& text) {
  json doc = json::parse(text, nullptr, false);
  if (!doc.is_object()) return std::nullopt;
  Checkpoint c;
  try {
    c.run = doc.at("run").get<std::string>();
    c.model = doc.at("model").get<std::string>();
    c.settings = doc.at("settings").get<std::string>();
    c.audio_sha256 = doc.at("audio_sha256").get<std::string>();
    c.started = doc.at("started").get<std::string>();
    c.state = doc.at("state").get<std::string>();
    c.next_frame = doc.at("next_frame").get<std::uint64_t>();
  } catch (const json::exception&) {
    return std::nullopt;
  }
  if (!TurnsFromList(doc.value("turns", json()), c.turns)) return std::nullopt;
  return c;
}

// Fail the diarize stage: any prior state (also complete or a crashed running)
// is replaced, because a failure must always be recorded.
void MarkFailed(const std::string& job_id, const std::string& message) {
  jobs::UpdateJob(job_id, [&](Job& j) {
    auto& s = j.diarize;
    if (s.state == JobState::kComplete) s = StageStatus{};
    if (s.state == JobState::kPending) {
      if (!TransitionStage(j, Stage::kDiarize, JobState::kRunning)) return false;
    }
    if (s.state == JobState::kFailed) {
      s.error = message;
      return true;
    }
    return TransitionStage(j, Stage::kDiarize, JobState::kFailed, message);
  });
}

DiarizeResult Fail(const std::string& job_id, const std::string& message,
                   const std::string& run_id = "") {
  MarkFailed(job_id, message);
  DiarizeResult r;
  r.state = JobState::kFailed;
  r.error = message;
  r.run_id = run_id;
  return r;
}

}  // namespace

std::string Sha256Hex(const std::string& data) {
  Sha256 sha;
  sha.Update(data.data(), data.size());
  return sha.Hex();
}

fs::path DiarizeDir(const std::string& job_id) { return jobs::JobDir(job_id) / "diarize"; }

std::optional<std::string> LatestDiarizeRun(const std::string& job_id) {
  auto text = ReadText(DiarizeDir(job_id) / "latest");
  if (!text) return std::nullopt;
  while (!text->empty() && (text->back() == '\n' || text->back() == '\r')) text->pop_back();
  if (text->empty()) return std::nullopt;
  return *text;
}

std::string TurnsToJson(const std::vector<SpeakerTurn>& turns) {
  return json{{"version", 1}, {"turns", TurnsJson(turns)}}.dump(2);
}

std::optional<std::vector<SpeakerTurn>> TurnsFromJson(const std::string& text) {
  json doc = json::parse(text, nullptr, false);
  if (!doc.is_object() || !doc.contains("turns") || doc.value("version", 0) != 1) {
    return std::nullopt;
  }
  std::vector<SpeakerTurn> turns;
  if (!TurnsFromList(doc["turns"], turns)) return std::nullopt;
  return turns;
}

std::optional<std::vector<SpeakerTurn>> LoadRunTurns(const std::string& job_id,
                                                     const std::string& run_id) {
  auto text = ReadText(RunDir(job_id, run_id) / "turns.json");
  if (!text) return std::nullopt;
  return TurnsFromJson(*text);
}

std::string ValidateJobAudio(const std::string& job_id, const Job& job, std::uint64_t* frames_out,
                             std::string* sha_out) {
  const auto path = jobs::JobDir(job_id) / "audio.wav";
  std::error_code ec;
  const auto size = fs::file_size(path, ec);
  if (ec) return "audio.wav is missing or unreadable";
  std::ifstream in(path, std::ios::binary);
  unsigned char head[12];
  if (!in.read(reinterpret_cast<char*>(head), 12) || std::memcmp(head, "RIFF", 4) != 0 ||
      std::memcmp(head + 8, "WAVE", 4) != 0) {
    return "audio.wav is corrupt: not a RIFF/WAVE file";
  }
  bool have_fmt = false;
  std::uint64_t data_bytes = 0, data_start = 0;
  std::uint64_t pos = 12;
  bool have_data = false;
  while (pos + 8 <= size) {
    unsigned char ch[8];
    in.clear();
    in.seekg(static_cast<std::streamoff>(pos));
    if (!in.read(reinterpret_cast<char*>(ch), 8)) break;
    const std::uint64_t len = Le32(ch + 4);
    if (std::memcmp(ch, "fmt ", 4) == 0) {
      unsigned char fmt[16];
      if (len < 16 || !in.read(reinterpret_cast<char*>(fmt), 16)) {
        return "audio.wav is corrupt: bad fmt chunk";
      }
      const auto tag = Le16(fmt);
      const auto channels = Le16(fmt + 2);
      const auto rate = Le32(fmt + 4);
      const auto bits = Le16(fmt + 14);
      if (tag != 3 || channels != 1 || rate != kCaptureSampleRate || bits != 32) {
        return "audio.wav is corrupt: unexpected format (need mono 16 kHz float32)";
      }
      have_fmt = true;
    } else if (std::memcmp(ch, "data", 4) == 0) {
      data_start = pos + 8;
      data_bytes = len;
      have_data = true;
      break;
    }
    pos += 8 + len + (len & 1);
  }
  if (!have_fmt || !have_data) return "audio.wav is corrupt: missing fmt or data chunk";
  if (data_start + data_bytes > size) {
    return "audio.wav is corrupt: header claims " + std::to_string(data_bytes) +
           " data bytes but the file holds only " + std::to_string(size - data_start);
  }
  if (data_bytes % 4 != 0) return "audio.wav is corrupt: data is not whole float32 frames";
  const std::uint64_t frames = data_bytes / 4;
  if (frames < job.committed_frames) {
    return "audio.wav is corrupt: " + std::to_string(frames) + " frames on disk, but " +
           std::to_string(job.committed_frames) + " were committed";
  }
  if (job.record.state == JobState::kComplete) {
    if (frames != job.committed_frames) {
      return "audio.wav is corrupt: record is complete with " +
             std::to_string(job.committed_frames) + " frames but the file holds " +
             std::to_string(frames);
    }
    std::string sha;
    if (!FileSha256(path, sha)) return "audio.wav cannot be read for its checksum";
    if (sha_out) *sha_out = sha;
  }
  if (frames_out) *frames_out = frames;
  return "";
}

DiarizeResult RunDiarizeStage(const std::string& job_id, IDiarizer& diarizer,
                              const DiarizeOptions& options) {
  DiarizeResult result;
  auto lock = jobs::StageLock::TryAcquire(job_id, Stage::kDiarize);
  if (!lock) {
    result.error = "diarize stage of job " + job_id + " is locked or the job is missing";
    return result;
  }
  auto job = jobs::LoadJob(job_id);
  if (!job) {
    result.error = "job " + job_id + " cannot be loaded";
    return result;
  }
  result.state = job->diarize.state;
  if (options.pending_only) {
    if (job->diarize.state != JobState::kPending) {
      result.ok = true;
      return result;
    }
    if (!(jobs::RecordInterrupted(job_id) ||
          (job->record.state == JobState::kComplete && job->record.percent == 100.0)) ||
        job->transcribe.state != JobState::kComplete || job->transcribe.percent != 100.0) {
      result.error = "automatic diarization requires complete recording and transcription";
      return result;
    }
  }

  if (job->audio_deleted) {
    result.state = JobState::kFailed;
    result.error = "the audio of job " + job_id + " was deleted";
    return result;
  }

  const bool incremental = diarizer.SupportsIncremental();
  // A recording that was interrupted is over too: its committed audio is diarized.
  const bool interrupted = jobs::RecordInterrupted(job_id);
  if (interrupted) job = jobs::LoadJob(job_id);  // the recorder's last watermark
  if (!job) {
    result.error = "job " + job_id + " cannot be loaded";
    return result;
  }
  const bool record_done = interrupted || job->record.state == JobState::kComplete;
  if (!record_done && !incremental) {
    result.error = "the record stage is not complete; diarize needs a finished recording";
    return result;
  }
  if (!record_done && job->record.state == JobState::kFailed) {
    result.error = "the record stage failed; diarize needs a finished recording";
    return result;
  }

  std::uint64_t total_frames = 0;
  std::string audio_sha;
  if (const auto bad = ValidateJobAudio(job_id, *job, &total_frames, &audio_sha); !bad.empty()) {
    return Fail(job_id, bad);
  }
  // Only the committed part of a growing recording is stable.
  const std::uint64_t usable =
      job->record.state == JobState::kComplete ? total_frames : job->committed_frames;
  if (usable == 0) {
    return Fail(job_id, "audio.wav holds no audio");
  }

  std::vector<float> samples;
  try {
    samples = ReadMonoWav(jobs::JobDir(job_id) / "audio.wav");
  } catch (const std::exception& e) {
    return Fail(job_id, std::string("audio.wav is corrupt: ") + e.what());
  }
  if (samples.size() < usable) {
    return Fail(job_id, "audio.wav is corrupt: decoded " + std::to_string(samples.size()) +
                            " frames, expected " + std::to_string(usable));
  }
  samples.resize(static_cast<std::size_t>(usable));

  // Resume a paused/failed run of the same audio, model and settings; else start a run.
  Checkpoint cp;
  bool resumed = false;
  const auto prior = job->diarize;
  if ((prior.state == JobState::kPaused || prior.state == JobState::kFailed ||
       prior.state == JobState::kRunning) &&
      !prior.checkpoint.empty()) {
    const json marker = json::parse(prior.checkpoint, nullptr, false);
    if (marker.is_object() && marker.contains("run") && marker["run"].is_string()) {
      const auto text = ReadText(RunDir(job_id, marker["run"].get<std::string>()) /
                                 "checkpoint.json");
      auto stored = text ? CheckpointFromJson(*text) : std::nullopt;
      if (stored && stored->model == diarizer.ModelId() &&
          stored->settings == diarizer.Settings() && incremental &&
          (stored->audio_sha256.empty() || audio_sha.empty() ||
           stored->audio_sha256 == audio_sha) &&
          stored->next_frame <= usable) {
        cp = std::move(*stored);
        resumed = true;
      }
    }
  }
  if (!resumed) {
    cp = Checkpoint{};
    const auto parent = DiarizeDir(job_id);
    const auto reservation = jobs::ReserveTimestampDirectory(parent);
    if (!reservation) return Fail(job_id, "cannot reserve a new run under " + parent.string());
    cp.run = reservation->id;
    cp.model = diarizer.ModelId();
    cp.settings = diarizer.Settings();
    cp.started = time::FormatUtc(reservation->utc_ms);
  }
  cp.audio_sha256 = audio_sha.empty() ? cp.audio_sha256 : audio_sha;
  result.run_id = cp.run;

  const auto run_dir = RunDir(job_id, cp.run);
  std::error_code ec;

  const std::string marker = json{{"run", cp.run}}.dump();
  const bool prepared = jobs::UpdateJob(job_id, [&](Job& j) {
    auto& s = j.diarize;
    if (s.state == JobState::kComplete || !resumed) s = StageStatus{};  // new versioned run
    if (s.state == JobState::kRunning) {
      s.error.clear();  // crashed worker: the stage lock proves nobody is running
    } else if (!TransitionStage(j, Stage::kDiarize, JobState::kRunning)) {
      return false;
    }
    s.checkpoint = marker;
    j.diarization_model = diarizer.ModelId();
    return true;
  });
  if (!prepared) {
    result.error = "diarize stage of job " + job_id + " cannot start";
    return result;
  }
  result.state = JobState::kRunning;

  // Percent only moves forward within a run.
  double percent = resumed ? prior.percent : 0.0;
  auto publish_progress = [&](double p) {
    percent = std::max(percent, std::clamp(p, 0.0, 99.0));
    jobs::UpdateJob(job_id, [&](Job& j) {
      j.diarize.percent = std::max(j.diarize.percent, percent);
      return true;
    });
  };
  auto pause = [&]() {
    DiarizeResult r;
    r.run_id = cp.run;
    r.state = JobState::kPaused;
    r.error = "cancelled";
    jobs::UpdateJob(job_id, [&](Job& j) {
      return TransitionStage(j, Stage::kDiarize, JobState::kPaused);
    });
    return r;
  };
  auto save_checkpoint = [&]() {
    return jobs::WriteFileAtomic(run_dir / "checkpoint.json", CheckpointJson(cp));
  };
  const auto cancelled = [&]() { return options.cancel && options.cancel(); };

  try {
    if (!incremental) {
      if (cancelled()) return pause();
      if (!save_checkpoint()) return Fail(job_id, "cannot write checkpoint", cp.run);
      bool stopped = false;
      auto turns = diarizer.Diarize(samples, [&](double p) {
        publish_progress(p);
        if (cancelled()) stopped = true;
        return !stopped;
      });
      if (stopped || !turns) return pause();
      cp.turns = std::move(*turns);
      cp.next_frame = usable;
    } else {
      const std::uint64_t step = std::max<std::uint64_t>(options.chunk_frames, 1);
      while (cp.next_frame < usable) {
        if (cancelled()) {
          if (!save_checkpoint()) return Fail(job_id, "cannot write checkpoint", cp.run);
          return pause();
        }
        const std::uint64_t to = std::min(usable, cp.next_frame + step);
        auto part = diarizer.Process(samples, cp.next_frame, to, cp.state);
        cp.turns.insert(cp.turns.end(), part.begin(), part.end());
        cp.next_frame = to;
        if (!save_checkpoint()) return Fail(job_id, "cannot write checkpoint", cp.run);
        publish_progress(100.0 * static_cast<double>(to) / static_cast<double>(usable));
      }
    }
  } catch (const std::exception& e) {
    return Fail(job_id, std::string("diarization failed: ") + e.what(), cp.run);
  }

  if (!record_done) {
    // Recording still growing: keep what is analysed, finish when it completes.
    if (!save_checkpoint()) return Fail(job_id, "cannot write checkpoint", cp.run);
    return pause();
  }

  // Publish the immutable run: turns, then metadata, then the latest pointer.
  std::sort(cp.turns.begin(), cp.turns.end(),
            [](const SpeakerTurn& a, const SpeakerTurn& b) { return a.start_sec < b.start_sec; });
  const auto finished = time::FormatUtc(time::NowMs());
  json speakers = json::array();
  {
    std::vector<int> ids;
    for (const auto& t : cp.turns) ids.push_back(t.cluster);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    for (int id : ids) speakers.push_back(id);
  }
  const json settings = json::parse(cp.settings, nullptr, false);
  const json meta = {{"version", 1},
                     {"run", cp.run},
                     {"job", job_id},
                     {"audio_sha256", cp.audio_sha256},
                     {"audio_frames", usable},
                     {"model", cp.model},
                     {"settings", settings.is_discarded() ? json(cp.settings) : settings},
                     {"tinto_version", kVersion},
                     {"started", cp.started},
                     {"finished", finished},
                     {"resumed", resumed},
                     {"speakers", speakers.size()}};
  if (!jobs::WriteFileAtomic(run_dir / "turns.json", TurnsToJson(cp.turns)) ||
      !jobs::WriteFileAtomic(run_dir / "meta.json", meta.dump(2)) ||
      !jobs::WriteFileAtomic(DiarizeDir(job_id) / "latest", cp.run + "\n")) {
    return Fail(job_id, "cannot publish diarize run " + cp.run, cp.run);
  }
  fs::remove(run_dir / "checkpoint.json", ec);
  jobs::UpdateJob(job_id, [&](Job& j) {
    return TransitionStage(j, Stage::kDiarize, JobState::kComplete);
  });
  result.ok = true;
  result.state = JobState::kComplete;
  result.turns = std::move(cp.turns);
  return result;
}

#ifndef TINTO_WITH_DIARIZATION
std::unique_ptr<IDiarizer> MakeSherpaDiarizer(const fs::path&, int, int) { return nullptr; }
#else
namespace {
class SherpaDiarizer : public IDiarizer {
 public:
  SherpaDiarizer(fs::path models, int threads, int speakers)
      : models_(std::move(models)), threads_(threads), speakers_(speakers) {}
  std::string ModelId() const override {
    return "sherpa-onnx:pyannote-segmentation-3.0+" + models_.filename().string();
  }
  std::string Settings() const override {
    const auto segmentation = ChooseSegmentation(models_);
    json settings{{"speakers", speakers_},
                  {"threshold", 0.5},
                  {"segmentation", segmentation.file.filename().string()},
                  {"dither", segmentation.dither}};
    if (speakers_ == 0) {
      settings["merge_distance"] = kSpeakerMergeDistance;
      settings["block_seconds"] = kAnalysisBlockSeconds;
    }
    return settings.dump();
  }
  std::optional<std::vector<SpeakerTurn>> Diarize(
      const std::vector<float>& samples, const std::function<bool(double)>& progress) override {
    if (!progress(0.0)) return std::nullopt;  // sherpa runs in one uninterruptible call
    auto turns = AnalyzeSpeakers(samples, models_, threads_, speakers_);
    progress(99.0);
    return turns;
  }

 private:
  fs::path models_;
  int threads_;
  int speakers_;
};
}  // namespace

std::unique_ptr<IDiarizer> MakeSherpaDiarizer(const fs::path& models, int threads, int speakers) {
  return std::make_unique<SherpaDiarizer>(models, threads, speakers);
}
#endif

}  // namespace tinto

#include "tinto/calibrate.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <iterator>
#include <fstream>
#include <ostream>
#include <vector>

#ifdef TINTO_WITH_WHISPER
#include "tinto/transcriber_factory.hpp"
#endif

namespace tinto {
namespace {

namespace fs = std::filesystem;

constexpr const char* kWhisperEngine = "whisper.cpp";
constexpr const char* kGgmlBaseUrl = "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/";

class Reporter {
 public:
  explicit Reporter(std::ostream* out) : out_(out) {}
  void Line(const std::string& text) const {
    if (out_) *out_ << "calibrate: " << text << std::endl;
  }

 private:
  std::ostream* out_;
};

std::string BuiltinFileName(const std::string& id) {
  if (id == "base") return "ggml-base-q5_1.bin";
  if (id == "small") return "ggml-small-q5_1.bin";
  if (id == "large-v3-turbo") return "ggml-large-v3-turbo-q5_0.bin";
  return {};
}

// Geometric mean of the reference probe RTFs of one device; 0 when there is none.
double ReferenceProbeRtf(const BenchProbe& probe, const std::string& device) {
  double log_sum = 0;
  int count = 0;
  for (const auto& entry : probe.rtf) {
    if (entry.device != device || entry.rtf <= 0) continue;
    log_sum += std::log(entry.rtf);
    ++count;
  }
  return count ? std::exp(log_sum / count) : 0.0;
}

bool BetterPrediction(const Prediction& a, const Prediction& b) {
  const double scale = std::max(a.predicted_rtf, b.predicted_rtf);
  if (std::fabs(a.predicted_rtf - b.predicted_rtf) > 1e-9 * scale) {
    return a.predicted_rtf < b.predicted_rtf;
  }
  if (a.file_size_bytes != b.file_size_bytes) return a.file_size_bytes < b.file_size_bytes;
  return a.id < b.id;
}

DownloadSpec SpecFor(const BenchCandidate& c) {
  const std::string file = GgmlFileName(c.id);
  return {file, GgmlUrl(file), static_cast<std::uintmax_t>(c.file_size_bytes), c.sha256};
}

class Flow {
 public:
  Flow(const Profile& hw, const BenchTable* table, const CalibrateOptions& options,
       const CalibrateEnv& env)
      : hw_(hw), table_(table), options_(options), env_(env), say_(env.out) {}

  CalibrationOutcome Run() {
    if (!table_) return Builtin("no usable bench table");
    const Selection selection = Lookup(*table_, hw_);
    std::vector<const BenchCandidate*> finalists;
    for (auto index : selection.transcription.finalists) {
      const auto& c = table_->candidates[index];
      if (c.engine == kWhisperEngine) finalists.push_back(&c);
    }
    if (finalists.empty()) return Builtin("no table candidate fits this machine");
    diarization_ = selection.diarization.pick >= 0
                       ? table_->candidates[selection.diarization.pick].id
                       : BuiltinDefaultPick(hw_).diarization;

    std::vector<Prediction> ranking;
    std::fill(std::begin(probe_rtf_), std::end(probe_rtf_), -1.0);
    if (finalists.size() == 1) {
      say_.Line("one finalist fits this machine; no speed probe needed");
      ranking.push_back(Reference(*finalists.front()));
      source_ = kSourceBenchTable;
    } else {
      std::string failure;
      if (!Probe(finalists, ranking, failure)) return Builtin(failure);
      source_ = kSourceCalibration;
    }
    return Finish(ranking);
  }

 private:
  static Prediction Reference(const BenchCandidate& c) {
    Prediction p;
    p.id = c.id;
    p.device = c.device;
    p.file_size_bytes = c.file_size_bytes;
    p.reference_rtf = p.predicted_rtf = c.reference_rtf;
    return p;
  }

  CalibrationOutcome Builtin(const std::string& reason) {
    const DefaultPick pick = BuiltinDefaultPick(hw_);
    CalibrationOutcome out;
    out.transcription_model = pick.transcription;
    out.diarization_model = pick.diarization;
    out.decision_source = kSourceBuiltin;
    out.reason = reason;
    say_.Line(reason + "; using the built-in default pick: " + pick.transcription +
              " (decision source: builtin)");
    out.warnings.push_back("the built-in default model was picked: " + reason);
    if (!options_.lazy) {
      std::string why = "no download is available";
      const std::string file = BuiltinFileName(pick.transcription);
      const auto asset = std::find_if(env_.builtin_assets.begin(), env_.builtin_assets.end(),
                                      [&](const ModelAsset& a) { return file == a.name; });
      if (asset != env_.builtin_assets.end() && env_.downloader) {
        const auto fetched = FetchVerified(
            *env_.downloader, {asset->name, asset->url, asset->bytes, asset->sha256},
            env_.models_dir / asset->name);
        out.model_ready = fetched.ok();
        if (!fetched.ok()) say_.Line("could not fetch the built-in model: " + fetched.message);
        why = fetched.message;
      }
      if (!out.model_ready) out.warnings.push_back("the built-in model was not downloaded: " + why);
    }
    return out;
  }

  bool Probe(const std::vector<const BenchCandidate*>& finalists, std::vector<Prediction>& ranking,
             std::string& failure) {
    if (!env_.runner || !env_.downloader) {
      failure = "speed measurement is not available in this build";
      return false;
    }
    // Probe model: the only download calibration needs before it has a pick.
    const BenchProbe& probe = table_->probe;
    const DownloadSpec probe_spec{GgmlFileName(probe.id), GgmlUrl(GgmlFileName(probe.id)),
                                  static_cast<std::uintmax_t>(probe.file_size_bytes), probe.sha256};
    const auto probe_file = env_.models_dir / probe_spec.name;
    const auto model = FetchVerified(*env_.downloader, probe_spec, probe_file);
    if (!model.ok()) {
      failure = "probe model unavailable (" + model.message + ")";
      return false;
    }
    if (!FindClip(failure)) return false;

    for (const char* device : {"cpu", "gpu"}) {
      const bool wanted = std::any_of(finalists.begin(), finalists.end(),
                                      [&](const auto* c) { return c->device == device; });
      const int slot = std::strcmp(device, "cpu") == 0 ? 0 : 1;
      if (!wanted) continue;
      std::string error;
      double rtf = 0;
      if (!env_.runner->Supports(device)) {
        error = "cannot be timed on this build";
      } else if (!env_.runner->Measure(probe_file, clip_, device, rtf, error)) {
        if (error.empty()) error = "measurement failed";
      } else if (!(rtf > 0) || !std::isfinite(rtf)) {
        error = "measured an unusable RTF";
      }
      const double reference = ReferenceProbeRtf(probe, device);
      if (error.empty() && reference <= 0) error = "the table has no reference probe RTF";
      if (!error.empty()) {
        say_.Line(std::string("skipping ") + device + " candidates: " + error);
        continue;
      }
      probe_rtf_[slot] = rtf;
      const double factor = rtf / reference;
      say_.Line(std::string("probe RTF on this machine (") + device + "): " + Num(rtf) +
                ", reference " + Num(reference) + ", scale " + Num(factor));
      for (const auto* c : finalists) {
        if (c->device != device) continue;
        Prediction p = Reference(*c);
        p.predicted_rtf = c->reference_rtf * factor;
        ranking.push_back(p);
      }
    }
    if (ranking.empty()) {
      failure = "no finalist could be predicted on this machine";
      return false;
    }
    std::sort(ranking.begin(), ranking.end(), BetterPrediction);
    return true;
  }

  bool FindClip(std::string& failure) {
    if (!options_.clip_override.empty()) {
      std::error_code error;
      if (!fs::is_regular_file(options_.clip_override, error)) {
        failure = "calibration clip not found: " + options_.clip_override.string();
        return false;
      }
      clip_ = options_.clip_override;
      say_.Line("using the local clip " + clip_.string() +
                " (predictions assume the table's clip)");
      return true;
    }
    const BenchProbe& probe = table_->probe;
    if (probe.clip_url.empty()) {
      failure = "the table has no clip_url; pass --clip <wav>";
      return false;
    }
    const auto dot = probe.clip_url.rfind('.');
    const std::string extension = dot == std::string::npos ? ".wav" : probe.clip_url.substr(dot);
    clip_ = env_.cache_dir / (probe.clip_id + extension);
    // The clip's size is not in the table: only its sha256 is checked.
    const auto clip = FetchVerified(*env_.downloader,
                                    {probe.clip_id, probe.clip_url, 0, probe.clip_sha256}, clip_);
    if (!clip.ok()) {
      failure = "calibration clip unavailable (" + clip.message + ")";
      return false;
    }
    return true;
  }

  CalibrationOutcome Finish(std::vector<Prediction> ranking) {
    CalibrationOutcome out;
    out.diarization_model = diarization_;
    out.decision_source = source_;
    out.probe_rtf_cpu = probe_rtf_[0];
    out.probe_rtf_gpu = probe_rtf_[1];
    for (const auto& p : ranking) {
      say_.Line("predicted " + p.id + " [" + p.device + "]: RTF " + Num(p.predicted_rtf) +
                " (reference " + Num(p.reference_rtf) + ")");
    }
    const bool verify = options_.verify && !options_.lazy && source_ == kSourceCalibration;
    if (options_.verify && !verify) {
      say_.Line(options_.lazy ? "--verify ignored: the winner is not downloaded with --lazy"
                              : "--verify skipped: nothing was probed");
    }

    std::size_t chosen = 0;
    for (std::size_t i = 0; i < ranking.size(); ++i) {
      auto& p = ranking[i];
      if (options_.lazy) break;
      const auto& c = Candidate(p.id);
      const auto file = env_.models_dir / GgmlFileName(c.id);
      if (!env_.downloader) return Builtin("no downloader available");
      const auto fetched = FetchVerified(*env_.downloader, SpecFor(c), file);
      if (!fetched.ok()) return Builtin(fetched.message);
      if (!verify) break;
      std::string error;
      double rtf = 0;
      if (!env_.runner->Measure(file, clip_, p.device, rtf, error) || !(rtf > 0)) {
        out.warnings.push_back("could not verify " + p.id + ": " +
                               (error.empty() ? "measurement failed" : error));
        say_.Line(out.warnings.back());
        chosen = i;  // keep the unverified pick rather than guessing
        break;
      }
      p.measured_rtf = rtf;
      const bool far_off = rtf > p.predicted_rtf * kVerifyRtfTolerance;
      say_.Line("verified " + p.id + ": measured RTF " + Num(rtf) + ", predicted " +
                Num(p.predicted_rtf) + (far_off ? " (far off)" : " (ok)"));
      if (!far_off) {
        chosen = i;
        break;
      }
      if (i + 1 == ranking.size()) {  // every finalist was far off: keep the fastest measured
        chosen = 0;
        for (std::size_t k = 0; k < ranking.size(); ++k) {
          if (ranking[k].measured_rtf > 0 &&
              (ranking[chosen].measured_rtf <= 0 || ranking[k].measured_rtf < ranking[chosen].measured_rtf)) {
            chosen = k;
          }
        }
        say_.Line("every finalist is far off its prediction; keeping the fastest measured: " +
                  ranking[chosen].id);
      } else {
        say_.Line("falling back to the next finalist");
      }
    }

    out.transcription_model = ranking[chosen].id;
    out.ranking = std::move(ranking);
    out.model_ready = !options_.lazy;
    if (options_.lazy) {
      say_.Line("--lazy: " + out.transcription_model +
                " is not downloaded yet; run 'tinto calibrate' without --lazy to fetch it");
    }
    say_.Line("picked " + out.transcription_model + " (decision source: " + out.decision_source + ")");
    return out;
  }

  const BenchCandidate& Candidate(const std::string& id) const {
    return *std::find_if(table_->candidates.begin(), table_->candidates.end(),
                         [&](const BenchCandidate& c) {
                           return c.id == id && c.kind == CandidateKind::kTranscription;
                         });
  }

  static std::string Num(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.3f", value);
    return text;
  }

  const Profile& hw_;
  const BenchTable* table_;
  const CalibrateOptions& options_;
  const CalibrateEnv& env_;
  Reporter say_;
  std::string diarization_;
  std::string source_;
  fs::path clip_;
  double probe_rtf_[2] = {-1, -1};  // cpu, gpu
};

#ifdef TINTO_WITH_WHISPER
// Mono 16 kHz WAV, PCM16 or float32, as the samples of one clip.
bool ReadClip(const fs::path& path, std::vector<float>& samples, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  auto u16 = [&](std::size_t at) { return static_cast<unsigned>(static_cast<unsigned char>(bytes[at]) |
                                    static_cast<unsigned char>(bytes[at + 1]) << 8); };
  auto u32 = [&](std::size_t at) { return u16(at) | (u16(at + 2) << 16); };
  if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
      std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
    error = "the clip is not a RIFF/WAVE file";
    return false;
  }
  unsigned format = 0, channels = 0, rate = 0, bits = 0;
  std::size_t data = 0, data_size = 0;
  for (std::size_t at = 12; at + 8 <= bytes.size();) {
    const std::size_t size = u32(at + 4);
    if (std::memcmp(bytes.data() + at, "fmt ", 4) == 0 && at + 8 + 16 <= bytes.size()) {
      format = u16(at + 8);
      channels = u16(at + 10);
      rate = u32(at + 12);
      bits = u16(at + 22);
    } else if (std::memcmp(bytes.data() + at, "data", 4) == 0) {
      data = at + 8;
      data_size = std::min(size, bytes.size() - data);
      break;
    }
    at += 8 + size + (size & 1);
  }
  const bool pcm16 = format == 1 && bits == 16;
  const bool f32 = format == 3 && bits == 32;
  if (channels != 1 || rate != 16000 || !(pcm16 || f32) || data == 0) {
    error = "the clip must be mono 16 kHz PCM16 or float32 WAV";
    return false;
  }
  if (pcm16) {
    for (std::size_t i = 0; i + 1 < data_size; i += 2) {
      samples.push_back(static_cast<std::int16_t>(u16(data + i)) / 32768.0f);
    }
  } else {
    for (std::size_t i = 0; i + 3 < data_size; i += 4) {
      float value;
      std::memcpy(&value, bytes.data() + data + i, 4);
      samples.push_back(value);
    }
  }
  if (samples.empty()) {
    error = "the clip has no audio";
    return false;
  }
  return true;
}

// The calibration clip is Spanish (see the table's probe.clip_id) and the benchmark measured with "es".
constexpr const char* kProbeLanguage = "es";

class WhisperProbeRunner : public IProbeRunner {
 public:
  explicit WhisperProbeRunner(const Profile& hw) : device_(hw.accel == "cpu" ? "cpu" : "gpu") {}
  bool Supports(const std::string& device) const override {
    return device == "cpu" || device == device_;
  }
  bool Measure(const fs::path& model, const fs::path& clip, const std::string& device, double& rtf,
               std::string& error) override {
    if (!Supports(device)) {
      error = "this build times " + device_ + " only";
      return false;
    }
    std::vector<float> samples;
    if (!ReadClip(clip, samples, error)) return false;
    // The table's reference RTFs were measured with a fixed language (the benchmark runner uses "es");
    // "auto" adds a language-detection pass per window and inflated the probe RTF by about 1.8x.
    try {
      const bool use_gpu = device == "gpu";
      auto transcriber = MakeWhisperTranscriber(model.string(), kProbeLanguage, 0, use_gpu);
      const auto start = std::chrono::steady_clock::now();
      const auto transcript =
          transcriber->Transcribe(samples.data(), samples.size(), 16000, [] { return false; });
      const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
      if (use_gpu && (transcript.backend.empty() || transcript.backend == "CPU")) {
        error = "the probe did not use a GPU backend";
        return false;
      }
      return ProbeRtf(transcript, elapsed.count(), samples.size() / 16000.0, rtf, error);
    } catch (const std::exception& e) {
      error = e.what();
      return false;
    }
  }

 private:
  std::string device_;
};
#endif

}  // namespace

bool ProbeRtf(const Transcript& transcript, double elapsed_seconds, double clip_seconds,
              double& rtf, std::string& error) {
  if (transcript.interrupted) {
    error = "the probe run was interrupted";
  } else if (transcript.text.empty() && transcript.tokens.empty()) {
    error = "the probe produced no transcription (the model may have failed to load)";
  } else if (!(elapsed_seconds > 0) || !(clip_seconds > 0)) {
    error = "the probe timing is not usable";
  } else {
    rtf = elapsed_seconds / clip_seconds;
    return true;
  }
  return false;
}

std::string AsrModelFileName(const std::string& id) {
  const std::string builtin = BuiltinFileName(id);
  return builtin.empty() ? GgmlFileName(id) : builtin;
}

std::string GgmlFileName(const std::string& id) {
  return (id.rfind("ggml-", 0) == 0 ? id : "ggml-" + id) + ".bin";
}

std::string GgmlUrl(const std::string& file_name) { return kGgmlBaseUrl + file_name; }

std::unique_ptr<IProbeRunner> MakeWhisperProbeRunner(const Profile& hw) {
#ifdef TINTO_WITH_WHISPER
  return std::make_unique<WhisperProbeRunner>(hw);
#else
  (void)hw;
  return nullptr;
#endif
}

CalibrationOutcome Calibrate(const Profile& hw, const BenchTable* table,
                             const CalibrateOptions& options, const CalibrateEnv& env) {
  return Flow(hw, table, options, env).Run();
}

}  // namespace tinto

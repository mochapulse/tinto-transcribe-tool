// Calibration flow with a scripted downloader and scripted timings (plan T21).
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "tinto/calibrate.hpp"
#include "tinto/diarize_stage.hpp"  // Sha256Hex

namespace fs = std::filesystem;
using namespace tinto;

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

std::string Content(char fill, std::size_t size) { return std::string(size, fill); }

// Serves scripted bodies by URL; records every call with the offset it resumed from.
class FakeDownloader : public IDownloader {
 public:
  std::map<std::string, std::string> bodies;
  std::vector<std::string> calls;
  std::vector<std::uintmax_t> offsets;
  bool available = true;
  bool fail = false;
  bool Available() const override { return available; }
  bool Fetch(const std::string& url, const fs::path& file) override {
    calls.push_back(url.substr(url.rfind('/') + 1));
    std::error_code error;
    const std::uintmax_t have = fs::is_regular_file(file, error) ? fs::file_size(file, error) : 0;
    offsets.push_back(have);
    const auto body = bodies.find(url);
    if (fail || body == bodies.end()) return false;
    std::ofstream out(file, std::ios::binary | std::ios::app);
    out << body->second.substr(static_cast<std::size_t>(have));
    return true;
  }
};

// Returns scripted RTFs per "<file>|<device>" and records the calls.
class FakeRunner : public IProbeRunner {
 public:
  std::map<std::string, double> rtf;
  std::vector<std::string> calls;
  bool supports_gpu = true;
  bool Supports(const std::string& device) const override { return device == "cpu" || supports_gpu; }
  bool Measure(const fs::path& model, const fs::path&, const std::string& device, double& out,
               std::string& error) override {
    const std::string key = model.filename().string() + "|" + device;
    calls.push_back(key);
    const auto it = rtf.find(key);
    if (it == rtf.end()) {
      error = "no scripted timing";
      return false;
    }
    out = it->second;
    return true;
  }
};

struct Scenario {
  BenchTable table;
  FakeDownloader downloader;
  FakeRunner runner;
  std::ostringstream log;
  fs::path root;
  Profile hw;
  CalibrateEnv env;

  std::string Url(const std::string& file) const { return GgmlUrl(file); }

  void AddCandidate(const std::string& id, const std::string& device, double wer, double rtf,
                    char fill, std::size_t size) {
    BenchCandidate c;
    c.id = id;
    c.device = device;
    c.engine = "whisper.cpp";
    c.error_rate = wer;
    c.reference_rtf = rtf;
    c.peak_ram_mb = 500;
    c.peak_vram_mb = device == "gpu" ? 1000 : 0;
    c.file_size_bytes = static_cast<std::int64_t>(size);
    const std::string body = Content(fill, size);
    c.sha256 = Sha256Hex(body);
    table.candidates.push_back(c);
    downloader.bodies[Url(GgmlFileName(id))] = body;
  }

  explicit Scenario(const fs::path& dir, bool gpu_machine = false) : root(dir) {
    fs::remove_all(root);
    fs::create_directories(root);
    hw.ram_gb = 32;
    hw.cores_physical = 8;
    hw.accel = gpu_machine ? "cuda" : "cpu";
    hw.vram_mb = gpu_machine ? 8000 : 0;
    const std::string probe_body = Content('p', 64);
    table.probe.id = "ggml-base-q5_1";
    table.probe.sha256 = Sha256Hex(probe_body);
    table.probe.file_size_bytes = 64;
    table.probe.clip_id = "clip";
    table.probe.clip_url = "https://example.test/clip.wav";
    const std::string clip_body = "clip-bytes";
    table.probe.clip_sha256 = Sha256Hex(clip_body);
    table.probe.rtf = {{"ref-a", "cpu", 0.2}, {"ref-a", "gpu", 0.1}};
    downloader.bodies[Url("ggml-base-q5_1.bin")] = probe_body;
    downloader.bodies[table.probe.clip_url] = clip_body;
    runner.rtf["ggml-base-q5_1.bin|cpu"] = 0.2;  // as fast as the reference machine
    runner.rtf["ggml-base-q5_1.bin|gpu"] = 0.1;
    env.downloader = &downloader;
    env.runner = &runner;
    env.out = &log;
    env.models_dir = root / "models";
    env.cache_dir = root / "cache";
  }

  CalibrationOutcome Run(const CalibrateOptions& options = {}) {
    return Calibrate(hw, &table, options, env);
  }
  bool Published(const std::string& id) const {
    return fs::is_regular_file(env.models_dir / GgmlFileName(id));
  }
};

bool Contains(const std::vector<std::string>& list, const std::string& item) {
  for (const auto& entry : list) if (entry == item) return true;
  return false;
}

bool Warned(const CalibrationOutcome& out, const std::string& part) {
  for (const auto& warning : out.warnings) {
    if (warning.find(part) != std::string::npos) return true;
  }
  return false;
}

void TestPickAndMandatoryDownloads(const fs::path& dir) {
  Scenario s(dir);
  s.AddCandidate("fast", "cpu", 0.100, 0.20, 'a', 100);
  s.AddCandidate("slow", "cpu", 0.098, 0.60, 'b', 200);   // within 5% of the best WER, slower
  s.AddCandidate("poor", "cpu", 0.300, 0.01, 'c', 300);   // outside the WER tolerance
  const auto out = s.Run();
  Check(out.decision_source == kSourceCalibration, "pick: decision source is calibration");
  Check(out.transcription_model == "fast", "pick: the fastest finalist wins, got " + out.transcription_model);
  Check(out.ranking.size() == 2, "pick: two finalists");
  // Only the probe model, the clip and the winner are downloaded: nothing else.
  const std::vector<std::string> expected = {"ggml-base-q5_1.bin", "clip.wav", "ggml-fast.bin"};
  Check(s.downloader.calls == expected, "pick: downloader call list is probe, clip, winner");
  Check(s.Published("fast") && !s.Published("slow") && !s.Published("poor"), "pick: only the winner is published");
  Check(!fs::exists(s.env.models_dir / "ggml-fast.bin.part"), "pick: no staging file left");
  Check(s.runner.calls.size() == 1, "pick: one probe measurement without --verify");
}

void TestSeparateScaleFactors(const fs::path& dir) {
  Scenario s(dir, true);
  s.AddCandidate("cpu-model", "cpu", 0.100, 0.20, 'a', 100);
  s.AddCandidate("gpu-model", "gpu", 0.100, 0.05, 'b', 100);
  // The reference table says the GPU model is 4x faster. This machine's GPU probe is 10x
  // slower than the reference while its CPU probe matches: the GPU model is predicted at
  // 0.5 and the CPU model (0.2) wins. A single shared factor would not give that.
  s.runner.rtf["ggml-base-q5_1.bin|gpu"] = 1.0;
  const auto out = s.Run();
  Check(out.transcription_model == "cpu-model", "scale: separate factors pick the cpu model, got " + out.transcription_model);
  bool seen = false;
  for (const auto& p : out.ranking) {
    if (p.id == "gpu-model") {
      seen = true;
      Check(std::abs(p.predicted_rtf - 0.5) < 1e-9, "scale: gpu prediction uses the gpu factor (10x)");
    }
    if (p.id == "cpu-model") Check(std::abs(p.predicted_rtf - 0.2) < 1e-9, "scale: cpu prediction uses the cpu factor (1x)");
  }
  Check(seen, "scale: both devices are ranked");
  Check(s.runner.calls.size() == 2, "scale: one probe run per device");
}

void TestTieGoesToSmaller(const fs::path& dir) {
  Scenario s(dir);
  s.AddCandidate("big", "cpu", 0.100, 0.30, 'a', 200);
  s.AddCandidate("tiny", "cpu", 0.100, 0.30, 'b', 100);
  Check(s.Run().transcription_model == "tiny", "tie: equal predicted RTF goes to the smaller file");
}

void TestVerifyFallback(const fs::path& dir) {
  Scenario s(dir);
  s.AddCandidate("first", "cpu", 0.100, 0.20, 'a', 100);
  s.AddCandidate("second", "cpu", 0.100, 0.40, 'b', 100);
  // First is predicted at 0.2 but really runs at 0.5 (2.5x, over kVerifyRtfTolerance).
  s.runner.rtf["ggml-first.bin|cpu"] = 0.5;
  s.runner.rtf["ggml-second.bin|cpu"] = 0.45;  // close to its 0.4 prediction
  CalibrateOptions options;
  options.verify = true;
  const auto out = s.Run(options);
  Check(out.transcription_model == "second", "verify: falls back to the next finalist, got " + out.transcription_model);
  Check(Contains(s.downloader.calls, "ggml-second.bin"), "verify: the fallback model is downloaded");
  Check(out.decision_source == kSourceCalibration, "verify: still a calibration decision");

  // Within tolerance: the winner stays and the next finalist is never downloaded.
  Scenario t(dir.string() + "-ok");
  t.AddCandidate("first", "cpu", 0.100, 0.20, 'a', 100);
  t.AddCandidate("second", "cpu", 0.100, 0.40, 'b', 100);
  t.runner.rtf["ggml-first.bin|cpu"] = 0.3;
  const auto kept = t.Run(options);
  Check(kept.transcription_model == "first", "verify: a measurement within 2x keeps the pick");
  Check(!Contains(t.downloader.calls, "ggml-second.bin"), "verify: no download of the next finalist");

  // Every finalist far off: keep the fastest measured one.
  Scenario u(dir.string() + "-all");
  u.AddCandidate("first", "cpu", 0.100, 0.20, 'a', 100);
  u.AddCandidate("second", "cpu", 0.100, 0.40, 'b', 100);
  u.runner.rtf["ggml-first.bin|cpu"] = 0.9;
  u.runner.rtf["ggml-second.bin|cpu"] = 1.5;
  Check(u.Run(options).transcription_model == "first", "verify: all far off keeps the fastest measured");
}

void TestResume(const fs::path& dir) {
  fs::remove_all(dir);
  fs::create_directories(dir);
  const std::string body = Content('r', 1000);
  FakeDownloader downloader;
  downloader.bodies["https://example.test/m.bin"] = body;
  const DownloadSpec spec{"m.bin", "https://example.test/m.bin", body.size(), Sha256Hex(body)};
  {
    std::ofstream(dir / "m.bin.part", std::ios::binary) << body.substr(0, 400);
  }
  const auto result = FetchVerified(downloader, spec, dir / "m.bin");
  Check(result.status == FetchStatus::kDownloaded, "resume: download succeeds");
  Check(result.resumed_from == 400, "resume: starts after the 400 bytes already staged");
  Check(downloader.offsets.size() == 1 && downloader.offsets[0] == 400, "resume: the downloader saw the staged prefix");
  Check(fs::file_size(dir / "m.bin") == 1000 && !fs::exists(dir / "m.bin.part"), "resume: published whole, staging gone");

  // A valid file is not downloaded again.
  FakeDownloader again;
  Check(FetchVerified(again, spec, dir / "m.bin").status == FetchStatus::kAlreadyPresent && again.calls.empty(),
        "resume: a valid file causes no transfer");

  // A complete staged file needs no transfer either.
  fs::remove(dir / "m.bin");
  { std::ofstream(dir / "m.bin.part", std::ios::binary) << body; }
  FakeDownloader complete;
  Check(FetchVerified(complete, spec, dir / "m.bin").ok() && complete.calls.empty(), "resume: complete staged file is published without a transfer");
}

void TestHashMismatchNotPublished(const fs::path& dir) {
  Scenario s(dir);
  s.AddCandidate("fast", "cpu", 0.100, 0.20, 'a', 100);
  s.AddCandidate("slow", "cpu", 0.100, 0.60, 'b', 100);
  // Same size, different bytes: the sha256 check must refuse it.
  s.downloader.bodies[s.Url("ggml-fast.bin")] = Content('X', 100);
  const auto out = s.Run();
  Check(!s.Published("fast"), "sha256: a mismatching file is not published");
  Check(!fs::exists(s.env.models_dir / "ggml-fast.bin.part"), "sha256: the bad staging file is removed");
  Check(out.decision_source == kSourceBuiltin, "sha256: falls back to the built-in pick");
  Check(s.log.str().find("built-in default pick") != std::string::npos, "sha256: the message says so");
  Check(Warned(out, "built-in default model was picked: "), "sha256: reported as a warning");

  const DownloadSpec spec{"x.bin", "https://example.test/x.bin", 100, Sha256Hex(Content('Y', 100))};
  FakeDownloader downloader;
  downloader.bodies[spec.url] = Content('Z', 100);
  const auto result = FetchVerified(downloader, spec, dir / "x.bin");
  Check(result.status == FetchStatus::kIntegrityError && !fs::exists(dir / "x.bin"),
        "sha256: FetchVerified reports an integrity error and publishes nothing");
}

void TestOffline(const fs::path& dir) {
  Scenario s(dir);
  s.AddCandidate("fast", "cpu", 0.100, 0.20, 'a', 100);
  s.AddCandidate("slow", "cpu", 0.100, 0.60, 'b', 100);
  s.downloader.available = false;
  auto out = s.Run();
  const auto expected = BuiltinDefaultPick(s.hw);
  Check(out.decision_source == kSourceBuiltin, "offline: decision source is builtin");
  Check(out.transcription_model == expected.transcription && out.diarization_model == expected.diarization,
        "offline: the built-in default pick is used");
  Check(!out.reason.empty() && s.log.str().find("built-in default pick") != std::string::npos,
        "offline: the message names the built-in pick");
  Check(s.downloader.calls.empty(), "offline: nothing was attempted without curl");

  Scenario n(dir.string() + "-net");
  n.AddCandidate("fast", "cpu", 0.100, 0.20, 'a', 100);
  n.AddCandidate("slow", "cpu", 0.100, 0.60, 'b', 100);
  n.downloader.fail = true;
  for (const char* file : {"ggml-base-q5_1.bin", "ggml-small-q5_1.bin", "ggml-large-v3-turbo-q5_0.bin"}) {
    n.env.builtin_assets.push_back({file, "https://example.test/builtin.bin", 100, "0"});
  }
  out = n.Run();
  Check(out.decision_source == kSourceBuiltin, "offline: a failing network falls back to builtin");
  Check(n.runner.calls.empty(), "offline: no timing without the probe model");
  Check(Warned(out, "built-in default model was picked: probe model unavailable"),
        "offline: the fallback is a warning");
  Check(!out.model_ready && Warned(out, "the built-in model was not downloaded: download failed"),
        "offline: a model that could not be fetched is a warning");

  const auto none = Calibrate(n.hw, nullptr, {}, n.env);
  Check(none.decision_source == kSourceBuiltin && none.reason.find("bench table") != std::string::npos,
        "offline: no table means the built-in pick");
}

void TestLazyAndSingleFinalist(const fs::path& dir) {
  Scenario s(dir);
  s.AddCandidate("fast", "cpu", 0.100, 0.20, 'a', 100);
  s.AddCandidate("slow", "cpu", 0.100, 0.60, 'b', 100);
  CalibrateOptions lazy;
  lazy.lazy = true;
  const auto out = s.Run(lazy);
  Check(out.transcription_model == "fast" && !out.model_ready && !s.Published("fast"), "lazy: winner picked, not downloaded");
  Check(!Contains(s.downloader.calls, "ggml-fast.bin"), "lazy: no winner download call");
  Check(out.warnings.empty(), "lazy: not downloading on request is no warning");

  Scenario one(dir.string() + "-one");
  one.AddCandidate("only", "cpu", 0.100, 0.20, 'a', 100);
  const auto single = one.Run();
  Check(single.transcription_model == "only" && single.decision_source == kSourceBenchTable,
        "single: the table pick stands without a probe");
  const std::vector<std::string> expected = {"ggml-only.bin"};
  Check(one.downloader.calls == expected && one.runner.calls.empty(), "single: only the winner is downloaded, nothing is timed");
}

void TestLocalClipAndUnsupportedDevice(const fs::path& dir) {
  Scenario s(dir, true);
  s.AddCandidate("cpu-model", "cpu", 0.100, 0.20, 'a', 100);
  s.AddCandidate("gpu-model", "gpu", 0.100, 0.05, 'b', 100);
  s.runner.supports_gpu = false;  // this build cannot time the gpu
  CalibrateOptions options;
  options.clip_override = dir / "local.wav";
  { std::ofstream(options.clip_override, std::ios::binary) << "local"; }
  const auto out = s.Run(options);
  Check(out.transcription_model == "cpu-model", "device: finalists of an untimeable device are dropped");
  Check(!Contains(s.downloader.calls, "clip.wav"), "clip: the local clip replaces the download");
}

void TestProbeFailureFallsBack(const fs::path& dir) {
  Scenario s(dir);
  s.AddCandidate("fast", "cpu", 0.100, 0.20, 'a', 100);
  s.AddCandidate("slow", "cpu", 0.100, 0.60, 'b', 100);
  s.runner.rtf.clear();  // every measurement reports an error
  const auto out = s.Run();
  Check(out.decision_source == kSourceBuiltin, "probe error: falls back to the built-in pick");
  Check(s.log.str().find("built-in default pick") != std::string::npos, "probe error: says so");
  Check(!s.Published("fast"), "probe error: no winner downloaded");

  double rtf = -1;
  std::string error;
  Transcript spoken;
  spoken.text = "hello";
  Check(ProbeRtf(spoken, 2.0, 10.0, rtf, error) && std::abs(rtf - 0.2) < 1e-9, "ProbeRtf: valid run");
  Check(!ProbeRtf(Transcript{}, 2.0, 10.0, rtf, error) && !error.empty(), "ProbeRtf: empty output is an error");
  Transcript cut = spoken;
  cut.interrupted = true;
  Check(!ProbeRtf(cut, 2.0, 10.0, rtf, error), "ProbeRtf: interrupted is an error");
  Check(!ProbeRtf(spoken, 0.0, 10.0, rtf, error) && !ProbeRtf(spoken, 1.0, 0.0, rtf, error),
        "ProbeRtf: zero duration is an error");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const fs::path base = argv[1];
  TestPickAndMandatoryDownloads(base / "pick");
  TestSeparateScaleFactors(base / "scale");
  TestTieGoesToSmaller(base / "tie");
  TestVerifyFallback(base / "verify");
  TestResume(base / "resume");
  TestHashMismatchNotPublished(base / "sha");
  TestOffline(base / "offline");
  TestLazyAndSingleFinalist(base / "lazy");
  TestProbeFailureFallsBack(base / "probefail");
  TestLocalClipAndUnsupportedDevice(base / "device");
  return failures == 0 ? 0 : 1;
}

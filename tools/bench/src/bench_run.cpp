// bench-run <runner> <wav> <reference> [options]
//
// Runs one candidate on one WAV, scores it against a reference and writes an immutable run
// file under the per-machine results directory. Exit codes: 0 run recorded as ok, 1 usage or
// I/O error, 2 run recorded but status is "does-not-fit" or "error".

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <string>

#include "bench/metrics.hpp"
#include "bench/catalog.hpp"
#include "bench/results.hpp"
#include "bench/runner.hpp"
#ifdef TINTO_WITH_WHISPER
#include "bench/runner_whisper.hpp"
#endif
#include "bench/runner_diarize.hpp"
#include "bench/sampler.hpp"
#include "bench/sha256.hpp"
#include "bench/text.hpp"
#include "tinto/profile.hpp"
#include "tinto/version.hpp"

#ifndef TINTO_BENCH_GIT_COMMIT
#define TINTO_BENCH_GIT_COMMIT "unknown"
#endif

namespace {

using namespace tinto::bench;

void Usage() {
  std::cerr << "usage: bench-run <runner> <wav> <reference> [--results-dir DIR] [--model-file FILE]\n"
               "                 [--model-id ID] [--tag KEY=VALUE]... [--split-sec N]\n"
               "                 [--segmentation FILE] [--embedding FILE] [--threads N] [--speakers N]\n"
               "runners: fake (echoes the reference text), fake-diarize (echoes reference turns),\n"
               "         whisper (whisper.cpp, needs --model-file; only when built with TINTO_WITH_WHISPER)"
#ifdef TINTO_BENCH_HAVE_SHERPA
               ",\n         sherpa (product diarization; needs --segmentation and --embedding)"
#endif
               "\n"
               "reference: UTF-8 text for transcription, or lines 'start end speaker' for diarization;\n"
               "           '-' means no diarization reference (turns and speaker count, no DER)\n"
               "--split-sec N: whisper only; decode pause-aligned chunks of at most N seconds instead of the whole recording\n"
               "              (recorded as chunking=... and tag.variant=split)\n"
               "results-dir default: tools/bench/results (git-ignored)\n";
}

Hardware DetectHardware() {
  const tinto::Profile p = tinto::DetectAndDecide();
  Hardware h;
  h.cpu = p.cpu;
  h.threads = p.threads_logical;
  h.ram_gb = p.ram_gb;
  h.gpu = p.gpu;
  h.accel = p.accel;
  const VramInfo vram = QueryVram();
  h.vram_mb = vram.available ? static_cast<int>(vram.total_mb) : 0;
  return h;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    Usage();
    return 1;
  }
  const std::string runner_name = argv[1];
  const std::string wav = argv[2];
  const std::string reference_path = argv[3];
  std::string results_dir = "tools/bench/results";
  std::string model_file;
  std::string model_id;
  std::string segmentation, embedding;
  int threads = 4, speakers = 0;
  double split_sec = 0;
  std::map<std::string, std::string> tags;  // --tag key=value, stored as settings "tag.<key>"
  for (int i = 4; i < argc; ++i) {
    const std::string arg = argv[i];
    if ((arg == "--results-dir" || arg == "--model-file" || arg == "--model-id" ||
         arg == "--segmentation" || arg == "--embedding") && i + 1 < argc) {
      (arg == "--results-dir" ? results_dir : arg == "--model-file" ? model_file
       : arg == "--segmentation" ? segmentation : arg == "--embedding" ? embedding : model_id) = argv[++i];
    } else if ((arg == "--threads" || arg == "--speakers") && i + 1 < argc) {
      char* end = nullptr;
      const long v = std::strtol(argv[++i], &end, 10);
      if (*end != '\0' || v < 0 || (arg == "--threads" && v < 1)) {
        Usage();
        return 1;
      }
      (arg == "--threads" ? threads : speakers) = static_cast<int>(v);
    } else if (arg == "--split-sec" && i + 1 < argc) {
      char* end = nullptr;
      split_sec = std::strtod(argv[++i], &end);
      if (*end != '\0' || split_sec < 5 || split_sec > 30) {  // whisper decodes 30 s windows
        std::cerr << "--split-sec must be between 5 and 30\n";
        return 1;
      }
    } else if (arg == "--tag" && i + 1 < argc) {
      const std::string kv = argv[++i];
      const std::size_t eq = kv.find('=');
      if (eq == std::string::npos || eq == 0) {
        Usage();
        return 1;
      }
      tags[kv.substr(0, eq)] = kv.substr(eq + 1);
    } else {
      Usage();
      return 1;
    }
  }

  if (split_sec > 0 && runner_name != "whisper") {
    std::cerr << "--split-sec applies to the whisper runner only\n";
    return 1;
  }
  if (split_sec > 0) tags["variant"] = "split";
  const bool no_reference = reference_path == "-";
  std::string reference_text;
#ifndef TINTO_WITH_WHISPER
  if (runner_name == "whisper") {
    std::cerr << "whisper runner is not available: built without TINTO_WITH_WHISPER\n";
    return 1;
  }
#endif
  if (!no_reference && !ReadFile(reference_path, &reference_text)) {
    std::cerr << "cannot read reference: " << reference_path << "\n";
    return 1;
  }

  Reference reference;
  std::unique_ptr<Runner> real_runner;
  FakeSpec spec;
  spec.model.id = model_id.empty() ? "fake/model" : model_id;
  spec.model.file = model_file;
  if (!model_file.empty()) {
    std::error_code ec;
    spec.model.size_bytes = static_cast<std::int64_t>(std::filesystem::file_size(model_file, ec));
  }
  if (runner_name == "fake") {
    spec.task = Task::kTranscribe;
    spec.transcript.text = reference_text;
    reference.text = reference_text;
  } else if (runner_name == "fake-diarize") {
    spec.task = Task::kDiarize;
    std::string error;
    if (!ParseTurns(reference_text, &reference.turns, &error)) {
      std::cerr << "bad reference turns: " << error << "\n";
      return 1;
    }
    spec.turns = reference.turns;
  } else if (runner_name == "whisper") {
#ifdef TINTO_WITH_WHISPER
    if (model_file.empty()) {
      std::cerr << "whisper runner needs --model-file\n";
      return 1;
    }
    real_runner = MakeWhisperRunner(model_file, model_id, split_sec);
    reference.text = reference_text;
#else
    std::cerr << "whisper runner is not available: built without TINTO_WITH_WHISPER\n";
    return 1;
#endif
  } else if (runner_name == "sherpa") {
#ifdef TINTO_BENCH_HAVE_SHERPA
    if (segmentation.empty() || embedding.empty()) {
      std::cerr << "sherpa needs --segmentation and --embedding\n";
      return 1;
    }
    if (!no_reference) {
      std::string error;
      if (!ParseTurns(reference_text, &reference.turns, &error)) {
        std::cerr << "bad reference turns: " << error << "\n";
        return 1;
      }
    }
    SherpaSpec sherpa_spec;
    sherpa_spec.segmentation_model = segmentation;
    sherpa_spec.embedding_model = embedding;
    sherpa_spec.threads = threads;
    sherpa_spec.speakers = speakers;
    real_runner = MakeSherpaRunner(sherpa_spec);
#else
    std::cerr << "this build has no sherpa runner (configure with -DTINTO_WITH_DIARIZATION=ON)\n";
    return 1;
#endif
  } else {
    std::cerr << "unknown runner: " << runner_name << "\n";
    Usage();
    return 1;
  }
  reference.has_turns = !no_reference;
  spec.name = runner_name;
  if (!real_runner) real_runner = std::make_unique<FakeRunner>(spec);
  Runner& runner = *real_runner;

  RunInputs inputs;
  inputs.hardware = DetectHardware();
  inputs.tinto_version = tinto::kVersion;
  inputs.git_commit = TINTO_BENCH_GIT_COMMIT;
  inputs.runner = runner.Name();
  inputs.task = runner.GetTask();
  inputs.audio_name = std::filesystem::path(wav).filename().string();
  inputs.audio_sha256 = Sha256FileHex(wav);
  inputs.reference_sha256 = Sha256Hex(reference_text);
  inputs.model = runner.Model();
  inputs.settings = runner.Settings();
  for (const auto& kv : tags) inputs.settings["tag." + kv.first] = kv.second;
  if (!inputs.model.file.empty()) {
    // Check the fit gate from the file size BEFORE hashing: a model that cannot fit is recorded
    // as does-not-fit by the runner's own load check, so hashing gigabytes of weights is wasted.
    const auto accel = inputs.settings.find("accel_used");
    const bool uses_gpu = accel != inputs.settings.end() && accel->second == "gpu";
    const VramInfo vram = QueryVram();
    const bool fits = WeightsFit(inputs.model.size_bytes, uses_gpu, FreeRamBytes(), vram.available,
                                 vram.free_mb).ok;
    if (!fits) {
      inputs.settings["weights_manifest"] = "not-checked-does-not-fit";
    } else {
      inputs.model_file_sha256 = Sha256FileHex(inputs.model.file);
      // D12: weights under a manifest directory are checked against its sha256 and the result is recorded.
      std::string expected;
      const ManifestStatus manifest =
          CheckManifestForFile(inputs.model.file, inputs.model_file_sha256, &expected);
      inputs.settings["weights_manifest"] = ManifestStatusName(manifest);
      if (manifest == ManifestStatus::kMismatch) {
        std::cerr << "model file does not match MANIFEST.json (expected " << expected
                  << ", got " << inputs.model_file_sha256 << "): refusing to run\n";
        return 1;
      }
    }
  }
  if (inputs.audio_sha256.empty()) {
    std::cerr << "cannot read audio: " << wav << "\n";
    return 1;
  }

  inputs.started_utc = UtcNowIso();
  const Measurement measurement = Measure(runner, wav);
  inputs.finished_utc = UtcNowIso();

  std::string path, error;
  for (int attempt = 0; attempt < 5; ++attempt) {
    inputs.run_id = MakeRunId(inputs.audio_sha256 + inputs.model.id + inputs.runner);
    const std::string record = BuildRunRecordJson(inputs, measurement, reference);
    if (WriteRun(results_dir, inputs.hardware, inputs.run_id, record, &path, &error)) {
      std::cout << path << "\n";
      return measurement.ok && FitGate(measurement.peak_ram_bytes, measurement.free_ram_bytes,
                                       measurement.vram_available, measurement.peak_vram_mb,
                                       measurement.free_vram_mb).ok
                 ? 0
                 : 2;
    }
  }
  std::cerr << "cannot write run: " << error << "\n";
  return 1;
}

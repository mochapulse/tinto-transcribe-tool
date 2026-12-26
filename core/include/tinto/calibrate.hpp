#pragma once

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

#include "tinto/bench_table.hpp"
#include "tinto/downloader.hpp"
#include "tinto/model_install.hpp"
#include "tinto/profile.hpp"
#include "tinto/transcriber.hpp"

// Calibration on a new PC (plan D9, D11, T21; `tinto init` and `tinto calibrate`).
// Quality comes from the shipped bench table; calibration measures speed only:
//   fit gate + WER -> finalists (Lookup) -> download the probe model -> measure the
//   probe on the calibration clip -> predict each finalist's RTF as
//   reference_rtf * probe_rtf_here / probe_rtf_reference (one factor per device) ->
//   pick the fastest finalist (ties to the smaller file) -> download only the winner
//   -> optionally verify its real RTF.
// Any failure ends in the built-in default pick (BuiltinDefaultPick), and says so.
namespace tinto {

// --verify: a finalist whose measured RTF exceeds this multiple of its predicted RTF is
// rejected and the next finalist is tried. Only "slower than predicted" counts: a faster
// model than predicted never needs a fallback.
inline constexpr double kVerifyRtfTolerance = 2.0;

inline constexpr const char* kSourceCalibration = "calibration";
inline constexpr const char* kSourceBenchTable = "bench-table";
inline constexpr const char* kSourceBuiltin = "builtin";

// Measures the real-time factor (processing seconds per audio second) of a model on a clip.
class IProbeRunner {
 public:
  virtual ~IProbeRunner() = default;
  // True when this build and machine can time `device` ("cpu" or "gpu").
  virtual bool Supports(const std::string& device) const = 0;
  virtual bool Measure(const std::filesystem::path& model, const std::filesystem::path& clip,
                       const std::string& device, double& rtf, std::string& error) = 0;
};

// Production runner: whisper.cpp transcribes the clip and a monotonic clock times it
// (`now` returns seconds; defaults to steady_clock). Without whisper in the build nothing
// is supported. The device is whatever backend the build uses: "gpu" on a machine with
// an accelerator, else "cpu".
std::unique_ptr<IProbeRunner> MakeWhisperProbeRunner(const Profile& hw);

struct CalibrateOptions {
  bool lazy = false;    // pick and record the winner but do not download it now
  bool verify = false;  // measure the winner's real RTF; fall back if far off (not with lazy)
  std::filesystem::path clip_override;  // local clip instead of the table's clip_url
};

struct CalibrateEnv {
  IDownloader* downloader = nullptr;
  IProbeRunner* runner = nullptr;
  std::ostream* out = nullptr;
  std::filesystem::path models_dir;  // winner and probe model files
  std::filesystem::path cache_dir;   // calibration clip
  std::vector<ModelAsset> builtin_assets;  // files of the built-in picks (RequiredModels())
};

struct Prediction {
  std::string id;
  std::string device;
  std::int64_t file_size_bytes = 0;
  double reference_rtf = 0;
  double predicted_rtf = 0;
  double measured_rtf = -1;  // -1 when not verified
};

struct CalibrationOutcome {
  std::string transcription_model;
  std::string diarization_model;
  std::string decision_source;  // kSourceCalibration | kSourceBenchTable | kSourceBuiltin
  std::string reason;           // why the built-in pick was used; empty otherwise
  bool model_ready = false;     // the transcription model file is in place
  // What went wrong without stopping the flow; also printed to `out` as it happens.
  std::vector<std::string> warnings;
  std::vector<Prediction> ranking;  // finalists, predicted fastest first
  double probe_rtf_cpu = -1;        // probe RTF measured on this machine, -1 when not measured
  double probe_rtf_gpu = -1;
};

// Runs the flow. `table` may be null (no usable bench table): the built-in pick is used.
// Never throws for network, integrity or measurement failures.
CalibrationOutcome Calibrate(const Profile& hw, const BenchTable* table,
                             const CalibrateOptions& options, const CalibrateEnv& env);

// Turns one timed probe run into an RTF. A failed model load (the transcriber then returns an
// empty transcript), an interrupted run, an empty transcription or a non-positive duration is a
// measurement error, never an RTF near zero.
bool ProbeRtf(const Transcript& transcript, double elapsed_seconds, double clip_seconds,
              double& rtf, std::string& error);

// File name of a ggml model id ("large-v3-turbo-q5_0" and "ggml-base-q5_1" both map to
// "ggml-<id>.bin").
std::string GgmlFileName(const std::string& id);

// File of a profile's transcription model: built-in size names ("base", "small",
// "large-v3-turbo") map to the files `tinto init` always shipped, any other id to GgmlFileName.
std::string AsrModelFileName(const std::string& id);

// Download URL of a whisper.cpp ggml model file.
std::string GgmlUrl(const std::string& file_name);

}  // namespace tinto

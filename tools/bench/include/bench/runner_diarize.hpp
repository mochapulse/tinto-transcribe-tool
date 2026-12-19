#pragma once
// Diarization runners and the diarization candidate eligibility table (plan T15, D10, Q9).

#include <memory>
#include <string>
#include <vector>

#include "bench/runner.hpp"

namespace tinto::bench {

struct DiarizeCandidate {
  std::string id;           // stable identifier
  std::string eligibility;  // "eligible" or "not-eligible"
  std::string format;       // weight format on disk (onnx, bin, nemo)
  std::string license;      // license note
  std::string reason;       // why it is (not) eligible
};

// Parses the tab-separated candidates table (id, eligibility, format, license, reason).
// '#' comment lines and blank lines are ignored. Returns false and sets `error` on a malformed
// row or an eligibility value other than "eligible" / "not-eligible".
bool ParseDiarizeCandidates(const std::string& text, std::vector<DiarizeCandidate>* out,
                            std::string* error);

#ifdef TINTO_BENCH_HAVE_SHERPA
struct SherpaSpec {
  std::string segmentation_model;  // e.g. sherpa-onnx-pyannote-segmentation-3-0/model.int8.onnx
  std::string embedding_model;     // e.g. sherpa-onnx-baseline/nemo_en_titanet_small.onnx
  int threads = 4;
  int speakers = 0;  // 0 = automatic count (the product default)
};

// Wraps the product's tinto::AnalyzeSpeakers (sherpa-onnx), so the benchmark measures what
// ships. Model init happens inside AnalyzeSpeakers, so it is part of wall_sec; load_sec only
// covers staging the model files under the names the product expects.
std::unique_ptr<Runner> MakeSherpaRunner(const SherpaSpec& spec);
#endif

}  // namespace tinto::bench

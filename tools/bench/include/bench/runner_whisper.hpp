#pragma once
// Whisper transcription runner: drives the same ITranscriber (whisper.cpp) the product uses.
// Only available when the core is built with TINTO_WITH_WHISPER.

#include <memory>
#include <string>

#include "bench/runner.hpp"

namespace tinto::bench {

std::unique_ptr<Runner> MakeWhisperRunner(const std::string& model_file, const std::string& model_id,
                                      double split_sec = 0);

}  // namespace tinto::bench

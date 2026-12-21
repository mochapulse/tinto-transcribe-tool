#pragma once

#include <memory>
#include <string>

#include "tinto/transcriber.hpp"

namespace tinto {

// Creates a local whisper.cpp transcriber from a ggml model file.
// `lang` is a whisper language code (e.g. "es", "en"). `threads` <= 0 selects
// hardware concurrency automatically. The default prefers an available GPU;
// CPU measurements disable GPU use. The transcriber reports initialization
// or inference failures when a window is submitted.
std::unique_ptr<ITranscriber> MakeWhisperTranscriber(const std::string& model_path,
                                                     const std::string& lang = "es",
                                                     int threads = 0,
                                                     bool use_gpu = true);

}  // namespace tinto

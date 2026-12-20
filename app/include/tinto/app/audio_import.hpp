#pragma once

#include <filesystem>
#include <string>

#include "tinto/app/types.hpp"

namespace tinto::app {

struct ImportRequest {
  std::filesystem::path wav;
  // true: the record stage is complete (a finished recording). false: the audio is in the
  // job but the record stage is still pending.
  bool complete = true;
};

struct ImportResult {
  Outcome outcome;
  std::string job_id;
  double seconds = 0.0;
};

// Builds a job whose audio.wav is the given file (converted to 16 kHz mono), with no
// recording and no VAD gate. For the sandbox and tests: the model stages need only audio.wav.
ImportResult ImportAudio(const ImportRequest& request);

}  // namespace tinto::app

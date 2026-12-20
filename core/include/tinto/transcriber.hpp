#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Transcription contract. Implementations wrap whisper.cpp (local) or the Groq
// backend. A transcriber reads a finished recording (audio.wav) at its own pace.
namespace tinto {

struct Token {
  std::string text;
  double start_sec;  // word-level timing when available (DTW), else segment
  double end_sec;
};

struct Transcript {
  std::string text;            // full text of this window
  std::vector<Token> tokens;   // optional word-level timing
  std::string error;           // nonempty when the backend could not process the window
  bool interrupted = false;   // cancellation left part of the window unfinished
};

using CancelTranscription = std::function<bool()>;

class ITranscriber {
 public:
  virtual ~ITranscriber() = default;

  // Transcribe a window of mono audio. Poll cancellation at backend checkpoints.
  virtual Transcript Transcribe(const float* samples, std::size_t count,
                                std::uint32_t sample_rate,
                                const CancelTranscription& should_cancel) = 0;
};

}  // namespace tinto

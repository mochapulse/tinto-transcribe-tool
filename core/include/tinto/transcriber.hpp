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
  double start_sec;  // relative to the window; one token per sentence (whisper segment)
  double end_sec;
};

struct Transcript {
  std::string text;            // full text of this window
  std::vector<Token> tokens;   // optional timed sentences; their texts make up `text`
  bool interrupted = false;   // cancellation left part of the window unfinished
  std::string backend;        // initialized inference backend, when known
};

using CancelTranscription = std::function<bool()>;

class ITranscriber {
 public:
  virtual ~ITranscriber() = default;

  // Transcribe a window of mono audio. Poll cancellation at backend checkpoints.
  // Throw on an inference error so callers do not commit an unfinished window.
  virtual Transcript Transcribe(const float* samples, std::size_t count,
                                std::uint32_t sample_rate,
                                const CancelTranscription& should_cancel) = 0;
};

}  // namespace tinto

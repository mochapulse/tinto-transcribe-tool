#pragma once
// Speed and diarization metrics, plus small file helpers shared by the harness.

#include <string>
#include <vector>

namespace tinto::bench {

struct SpeakerTurn {
  double start = 0;  // seconds
  double end = 0;
  std::string speaker;
};

// Real-time factor: processing wall time divided by audio duration (lower is faster).
double Rtf(double wall_sec, double audio_sec);

struct DerResult {
  double der = 0;            // (miss + false alarm + confusion) / reference speech time
  double miss = 0;           // seconds of reference speech not covered by the hypothesis
  double false_alarm = 0;    // seconds of hypothesis speech beyond the reference
  double confusion = 0;      // seconds attributed to the wrong (mapped) speaker
  double reference_sec = 0;  // total reference speaker-time (overlap counted per speaker)
  int reference_speakers = 0;
  int hypothesis_speakers = 0;
  int speaker_count_error = 0;  // |hypothesis speakers - reference speakers|
};

// Diarization error rate. Hypothesis labels are mapped one-to-one to reference labels so
// that matched time is maximal (Hungarian assignment). Time is scored on a 10 ms grid;
// frames within `collar_sec` of a reference turn boundary are not scored (default 0).
DerResult Der(const std::vector<SpeakerTurn>& reference, const std::vector<SpeakerTurn>& hypothesis,
              double collar_sec = 0.0);

// Parses text lines "start end speaker" (seconds; '#' comments and blank lines ignored).
// Returns false and sets `error` on a malformed line.
bool ParseTurns(const std::string& text, std::vector<SpeakerTurn>* turns, std::string* error);

// Duration in seconds of a RIFF/WAVE file (PCM or float); negative when unreadable.
double WavDurationSec(const std::string& path);

// Reads a whole file; returns false when it cannot be read.
bool ReadFile(const std::string& path, std::string* contents);

}  // namespace tinto::bench

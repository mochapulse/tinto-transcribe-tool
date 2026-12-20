#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Time map of a staged job's audio.wav (plan D5). The WAV holds speech only, so
// a frame offset in the file is not a meeting time. The map lists every speech
// chunk with its WAV offset and the wall-clock UTC time it was captured, which
// lets a transcript say "12:30 into the meeting". Pure and I/O free; the file
// form is timemap.json (versioned).
namespace tinto {

inline constexpr int kTimeMapFormatVersion = 1;

struct TimeMapChunk {
  std::uint64_t wav_frame = 0;      // first frame of the chunk inside audio.wav
  std::uint64_t frames = 0;         // chunk length in frames
  std::uint64_t session_frame = 0;  // first frame on the capture timeline
  std::int64_t utc_ms = 0;          // wall-clock UTC of the chunk start (ms since epoch)
};

class TimeMap {
 public:
  explicit TimeMap(std::uint32_t sample_rate = 16000, std::int64_t session_start_utc_ms = 0);

  std::uint32_t sample_rate() const { return sample_rate_; }
  std::int64_t session_start_utc_ms() const { return session_start_utc_ms_; }
  const std::vector<TimeMapChunk>& chunks() const { return chunks_; }

  // Frames covered by the chunks (== the WAV length when every chunk is mapped).
  std::uint64_t total_frames() const;

  // Append the next speech chunk. It lands right after the previous chunk in the
  // WAV; `session_frame` is its start on the capture timeline. Returns false (and
  // changes nothing) for an empty chunk or one that starts before the previous
  // one ended on the capture timeline.
  bool AddChunk(std::uint64_t session_frame, std::uint64_t frames);

  // Wall-clock UTC (ms since epoch) of a WAV frame; nullopt past the mapped audio.
  // total_frames() itself maps to the end of the last chunk.
  std::optional<std::int64_t> UtcMsAtWavFrame(std::uint64_t wav_frame) const;

  // Reverse lookup: the WAV frame captured at a wall-clock time, nullopt when that
  // time falls in a removed (silent) gap or outside the recording.
  std::optional<std::uint64_t> WavFrameAtUtcMs(std::int64_t utc_ms) const;

  // Seconds of meeting time (capture timeline) of a WAV frame.
  std::optional<double> SessionSecondsAtWavFrame(std::uint64_t wav_frame) const;

 private:
  std::uint32_t sample_rate_;
  std::int64_t session_start_utc_ms_;
  std::vector<TimeMapChunk> chunks_;
};

std::string ToJson(const TimeMap& map);
// nullopt on malformed JSON, missing fields, unsupported version, or chunks that
// are not contiguous in the WAV / not ordered on the capture timeline.
std::optional<TimeMap> TimeMapFromJson(const std::string& text);

}  // namespace tinto

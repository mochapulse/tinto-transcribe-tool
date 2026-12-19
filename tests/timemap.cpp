#include <iostream>
#include <string>

#include "tinto/timemap.hpp"

namespace {
int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}
}  // namespace

int main() {
  using namespace tinto;
  const std::int64_t start = 1'700'000'000'000;
  TimeMap map(16000, start);
  Check(map.total_frames() == 0, "empty map has no frames");
  Check(!map.UtcMsAtWavFrame(0).has_value(), "empty map maps nothing");

  // Chunk A: 1 s at session second 2; chunk B: 0.5 s at session second 10 (8 s gap removed).
  Check(map.AddChunk(32000, 16000), "add chunk A");
  Check(map.AddChunk(160000, 8000), "add chunk B");
  Check(map.total_frames() == 24000, "total frames");
  Check(map.chunks()[1].wav_frame == 16000, "chunk B is contiguous in the WAV");
  Check(!map.AddChunk(100000, 100), "chunk before the previous end is rejected");
  Check(!map.AddChunk(170000, 0), "empty chunk is rejected");
  Check(map.total_frames() == 24000, "rejected chunks change nothing");

  Check(map.UtcMsAtWavFrame(0) == start + 2000, "A start");
  Check(map.UtcMsAtWavFrame(8000) == start + 2500, "inside A");
  Check(map.UtcMsAtWavFrame(16000) == start + 10000, "B start (silence removed)");
  Check(map.UtcMsAtWavFrame(24000) == start + 10500, "end of B");
  Check(!map.UtcMsAtWavFrame(24001).has_value(), "past the audio");
  Check(map.SessionSecondsAtWavFrame(16000) == 10.0, "session seconds of B");

  Check(map.WavFrameAtUtcMs(start + 2500) == 8000u, "reverse inside A");
  Check(map.WavFrameAtUtcMs(start + 10000) == 16000u, "reverse B start");
  Check(!map.WavFrameAtUtcMs(start + 5000).has_value(), "reverse in a removed gap");
  Check(!map.WavFrameAtUtcMs(start - 1).has_value(), "reverse before the session");

  // JSON round trip and validation.
  const std::string text = ToJson(map);
  Check(text.find("\"version\": 1") != std::string::npos, "version field present");
  const auto back = TimeMapFromJson(text);
  Check(back && back->chunks().size() == 2 && back->total_frames() == 24000 &&
            back->chunks()[1].utc_ms == start + 10000 && back->session_start_utc_ms() == start,
        "round trip");
  Check(!TimeMapFromJson("not json"), "malformed JSON rejected");
  Check(!TimeMapFromJson("{\"version\":2,\"sample_rate\":16000,\"session_start_utc_ms\":0,\"chunks\":[]}"),
        "unsupported version rejected");
  Check(!TimeMapFromJson("{\"version\":1,\"sample_rate\":16000,\"session_start_utc_ms\":0,"
                         "\"chunks\":[{\"wav_frame\":5,\"frames\":10,\"session_frame\":0}]}"),
        "non-contiguous chunk rejected");
  Check(!TimeMapFromJson("{\"version\":1,\"sample_rate\":16000,\"chunks\":[]}"),
        "missing field rejected");
  Check(TimeMapFromJson(ToJson(TimeMap(16000, 5))).has_value(), "empty map round trips");

  if (failures) return 1;
  std::cout << "timemap: ok\n";
  return 0;
}

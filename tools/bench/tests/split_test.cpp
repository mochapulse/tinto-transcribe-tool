// SplitAtPauses: chunks cover the audio exactly, stay within the limit and end on the quietest spot.
#include <cmath>
#include <vector>

#include "bench/split.hpp"
#include "check.hpp"

using namespace tinto::bench;

namespace {

constexpr int kRate = 16000;

// `seconds` of a 300 Hz tone with silent gaps of 0.5 s starting at each time in `gaps`.
std::vector<float> Tone(double seconds, const std::vector<double>& gaps) {
  std::vector<float> s(static_cast<std::size_t>(seconds * kRate));
  for (std::size_t i = 0; i < s.size(); ++i) s[i] = 0.5f * static_cast<float>(std::sin(2 * 3.14159265358979 * 300 * i / kRate));
  for (const double g : gaps) {
    for (std::size_t i = static_cast<std::size_t>(g * kRate); i < static_cast<std::size_t>((g + 0.5) * kRate) && i < s.size(); ++i) s[i] = 0;
  }
  return s;
}

}  // namespace

int main() {
  CHECK(SplitAtPauses({}, kRate, 20).empty());

  // Short audio and a non-positive limit stay whole.
  const auto small = Tone(10, {});
  CHECK_EQ(SplitAtPauses(small, kRate, 20).size(), static_cast<std::size_t>(1));
  CHECK_EQ(SplitAtPauses(Tone(50, {}), kRate, 0).size(), static_cast<std::size_t>(1));

  // 50 s with pauses at 15.0 s and 33.0 s and a 20 s limit: the first cut falls in the 15.0-15.5 s pause (inside
  // the 12-20 s search window), the second in the 33.0-33.5 s pause (15.25 + 12 .. 15.25 + 20).
  const auto audio = Tone(50, {15.0, 33.0});
  const auto chunks = SplitAtPauses(audio, kRate, 20);
  CHECK_EQ(chunks.size(), static_cast<std::size_t>(3));
  std::size_t expect = 0;
  for (const auto& c : chunks) {
    CHECK_EQ(c.begin, expect);
    CHECK(c.end > c.begin);
    CHECK(c.end - c.begin <= static_cast<std::size_t>(20 * kRate));
    expect = c.end;
  }
  CHECK_EQ(expect, audio.size());
  CHECK(chunks[0].end >= static_cast<std::size_t>(15.0 * kRate) && chunks[0].end <= static_cast<std::size_t>(15.5 * kRate));
  CHECK(chunks[1].end >= static_cast<std::size_t>(33.0 * kRate) && chunks[1].end <= static_cast<std::size_t>(33.5 * kRate));

  // Deterministic: the same audio gives the same cuts.
  const auto again = SplitAtPauses(audio, kRate, 20);
  CHECK_EQ(again.size(), chunks.size());
  for (std::size_t i = 0; i < chunks.size(); ++i) CHECK_EQ(again[i].end, chunks[i].end);

  // The search starts at 60% of the limit: a pause earlier than that (8 s of a 20 s limit) is not used as a cut.
  const auto early = SplitAtPauses(Tone(30, {8.0}), kRate, 20);
  CHECK(early.size() >= 2);
  CHECK(early[0].end >= static_cast<std::size_t>(12.0 * kRate));
  CHECK(early[0].end <= static_cast<std::size_t>(20.0 * kRate));

  // No pause at all: still cuts within the limit and covers everything.
  const auto flat = SplitAtPauses(Tone(65, {}), kRate, 20);
  CHECK(flat.size() >= 4);
  CHECK_EQ(flat.back().end, static_cast<std::size_t>(65 * kRate));
  for (const auto& c : flat) CHECK(c.end - c.begin <= static_cast<std::size_t>(20 * kRate));
  TEST_MAIN_END();
}

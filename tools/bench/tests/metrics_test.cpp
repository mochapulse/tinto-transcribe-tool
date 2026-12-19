#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

#include "bench/metrics.hpp"
#include "check.hpp"

using namespace tinto::bench;
namespace fs = std::filesystem;

namespace {
SpeakerTurn T(double s, double e, const char* who) { return SpeakerTurn{s, e, who}; }

void WriteWav(const std::string& path, int seconds) {
  const std::uint32_t rate = 16000, bytes = rate * 2 * seconds;
  std::ofstream out(path, std::ios::binary);
  auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) out.put(char((v >> (8 * i)) & 0xFF)); };
  auto u16 = [&](std::uint16_t v) { out.put(char(v & 0xFF)); out.put(char(v >> 8)); };
  out.write("RIFF", 4); u32(36 + bytes); out.write("WAVEfmt ", 8);
  u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
  out.write("data", 4); u32(bytes);
  out << std::string(bytes, '\0');
}
}  // namespace

int main(int, char** argv) {
  CHECK_NEAR(Rtf(30.0, 60.0), 0.5, 1e-12);
  CHECK_NEAR(Rtf(120.0, 60.0), 2.0, 1e-12);
  CHECK_NEAR(Rtf(1.0, 0.0), 0.0, 1e-12);

  // DER by hand. Reference: A 0-10, B 10-20 (20 s). Hypothesis: X 0-10, Y 10-15, X 15-20.
  // Best mapping A->X, B->Y; only 15-20 (B heard as X) is wrong: confusion 5 s -> 5/20.
  {
    const auto d = Der({T(0, 10, "A"), T(10, 20, "B")}, {T(0, 10, "X"), T(10, 15, "Y"), T(15, 20, "X")});
    CHECK_NEAR(d.der, 0.25, 1e-9);
    CHECK_NEAR(d.confusion, 5.0, 1e-9);
    CHECK_NEAR(d.miss, 0.0, 1e-9);
    CHECK_NEAR(d.false_alarm, 0.0, 1e-9);
    CHECK_EQ(d.speaker_count_error, 0);
  }
  // Miss: reference A 0-10, hypothesis covers 0-6 -> 4 s missed of 10.
  {
    const auto d = Der({T(0, 10, "A")}, {T(0, 6, "A")});
    CHECK_NEAR(d.der, 0.4, 1e-9);
    CHECK_NEAR(d.miss, 4.0, 1e-9);
  }
  // False alarm + over-clustering: extra speaker B 10-12 -> 2/10, speaker count error 1.
  {
    const auto d = Der({T(0, 10, "A")}, {T(0, 10, "A"), T(10, 12, "B")});
    CHECK_NEAR(d.der, 0.2, 1e-9);
    CHECK_NEAR(d.false_alarm, 2.0, 1e-9);
    CHECK_EQ(d.speaker_count_error, 1);
    CHECK_EQ(d.hypothesis_speakers, 2);
    CHECK_EQ(d.reference_speakers, 1);
  }
  // Overlap: reference A 0-10 and B 5-10 (15 speaker-seconds); hypothesis has only A -> miss 5 -> 1/3.
  {
    const auto d = Der({T(0, 10, "A"), T(5, 10, "B")}, {T(0, 10, "A")});
    CHECK_NEAR(d.der, 5.0 / 15.0, 1e-9);
    CHECK_EQ(d.speaker_count_error, 1);
  }
  // Boundary 0.2 s late: 0.2 s confusion of 20 s = 0.01; a 0.25 s collar forgives it.
  {
    const std::vector<SpeakerTurn> ref = {T(0, 10, "A"), T(10, 20, "B")};
    const std::vector<SpeakerTurn> hyp = {T(0, 10.2, "X"), T(10.2, 20, "Y")};
    CHECK_NEAR(Der(ref, hyp).der, 0.01, 1e-9);
    CHECK_NEAR(Der(ref, hyp, 0.25).der, 0.0, 1e-9);
  }
  // Label names do not matter: a perfect result under swapped names is 0.
  CHECK_NEAR(Der({T(0, 5, "A"), T(5, 10, "B")}, {T(0, 5, "2"), T(5, 10, "1")}).der, 0.0, 1e-9);

  // Turns file parsing.
  {
    std::vector<SpeakerTurn> turns;
    std::string error;
    CHECK(ParseTurns("# comment\n0.0 1.5 A\n\n1.5 3 B  # tail\n", &turns, &error));
    CHECK_EQ(turns.size(), std::size_t(2));
    CHECK_NEAR(turns[1].start, 1.5, 1e-12);
    CHECK_EQ(turns[1].speaker, std::string("B"));
    CHECK(!ParseTurns("0 1\n", &turns, &error));
    CHECK(!error.empty());
  }

  // WAV duration: 2 s of 16 kHz mono 16-bit.
  const fs::path dir = fs::path(argv[1]);
  fs::create_directories(dir);
  WriteWav((dir / "two.wav").string(), 2);
  CHECK_NEAR(WavDurationSec((dir / "two.wav").string()), 2.0, 1e-9);
  CHECK(WavDurationSec((dir / "missing.wav").string()) < 0);
  fs::remove_all(dir);
  TEST_MAIN_END();
}

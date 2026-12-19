// T15: candidates table, fit-gate path, DER control and the optional real sherpa runner.
// usage: bench-diarize-test <candidates.tsv> <scratch-dir> <bench-run> [segmentation.onnx embedding.onnx]
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "bench/metrics.hpp"
#include "bench/results.hpp"
#include "bench/runner.hpp"
#include "bench/runner_diarize.hpp"
#include "check.hpp"
#include "json.hpp"

using namespace tinto::bench;
namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr double kPi = 3.14159265358979323846;

// Deterministic control: speaker A is a 220 Hz tone, speaker B a 440 Hz tone, 5 s each.
void WriteToneWav(const std::string& path) {
  const std::uint32_t rate = 16000, seconds = 10, samples = rate * seconds;
  std::ofstream out(path, std::ios::binary);
  auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) out.put(char((v >> (8 * i)) & 0xFF)); };
  auto u16 = [&](std::uint16_t v) { out.put(char(v & 0xFF)); out.put(char(v >> 8)); };
  out.write("RIFF", 4); u32(36 + samples * 2); out.write("WAVEfmt ", 8);
  u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
  out.write("data", 4); u32(samples * 2);
  for (std::uint32_t i = 0; i < samples; ++i) {
    const double f = i < rate * 5 ? 220.0 : 440.0;
    u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(8000.0 * std::sin(2 * kPi * f * i / rate))));
  }
}

std::vector<SpeakerTurn> Control(double boundary) {
  return {{0, boundary, "A"}, {boundary, 10, "B"}};
}

RunInputs Inputs(const Runner& r) {
  RunInputs in;
  in.runner = r.Name();
  in.task = Task::kDiarize;
  in.model = r.Model();
  in.run_id = "test";
  return in;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  const fs::path dir = argv[2];
  const std::string exe = argv[3];
  fs::remove_all(dir);
  fs::create_directories(dir);

  // Eligibility table (D10, Q9): only the sherpa baseline is eligible.
  std::string text, error;
  CHECK(ReadFile(argv[1], &text));
  std::vector<DiarizeCandidate> rows;
  CHECK(ParseDiarizeCandidates(text, &rows, &error));
  int eligible = 0;
  bool pyannote = false, diarizen = false, sortformer1 = false, sortformer2 = false;
  for (const auto& r : rows) {
    CHECK(!r.reason.empty());
    if (r.eligibility == "eligible") {
      ++eligible;
      CHECK_EQ(r.id, std::string("sherpa-onnx-baseline"));
    }
    pyannote |= r.id == "pyannote-community-1" && r.eligibility == "not-eligible";
    diarizen |= r.id.rfind("diarizen", 0) == 0 && r.eligibility == "not-eligible";
    sortformer1 |= r.id == "sortformer-4spk-v1" && r.eligibility == "not-eligible";
    sortformer2 |= r.id == "sortformer-streaming-4spk-v2.1" && r.eligibility == "not-eligible";
  }
  CHECK_EQ(eligible, 1);
  CHECK(pyannote && diarizen && sortformer1 && sortformer2);
  CHECK(!ParseDiarizeCandidates("a\tmaybe\tonnx\tmit\treason\n", &rows, &error));
  CHECK(!ParseDiarizeCandidates("a\teligible\tonnx\n", &rows, &error));
  CHECK(ParseDiarizeCandidates("# comment\n\nb\tnot-eligible\tbin\tmit\twhy\r\n", &rows, &error));
  CHECK_EQ(rows.size(), std::size_t(1));

  const std::string wav = (dir / "tones.wav").string();
  WriteToneWav(wav);

  // Plumbing with a fake runner: an exact echo scores 0, a 1 s misplaced boundary scores 0.1.
  {
    FakeSpec spec;
    spec.task = Task::kDiarize;
    spec.turns = Control(5);
    FakeRunner runner(spec);
    Measurement m = Measure(runner, wav);
    CHECK(m.ok);
    Reference ref;
    ref.turns = Control(5);
    json r = json::parse(BuildRunRecordJson(Inputs(runner), m, ref));
    CHECK_EQ(r.at("status").get<std::string>(), std::string("ok"));
    CHECK_NEAR(r.at("metrics").at("der").get<double>(), 0.0, 1e-9);
    CHECK_EQ(r.at("metrics").at("speaker_count_error").get<int>(), 0);
    CHECK_EQ(r.at("output").at("turns").size(), std::size_t(2));

    ref.turns = Control(6);
    r = json::parse(BuildRunRecordJson(Inputs(runner), m, ref));
    CHECK_NEAR(r.at("metrics").at("der").get<double>(), 0.1, 1e-6);

    // Fit gate: peak RAM above 80% of free RAM is recorded as does-not-fit; DER is kept.
    m.free_ram_bytes = 1000 * 1024 * 1024;
    m.peak_ram_bytes = 900 * 1024 * 1024;
    r = json::parse(BuildRunRecordJson(Inputs(runner), m, ref));
    CHECK_EQ(r.at("status").get<std::string>(), std::string("does-not-fit"));
    CHECK(!r.at("fit").at("ok").get<bool>());
    CHECK(r.at("metrics").contains("der"));

    // No reference: turns and speaker count are recorded, DER is not.
    m.peak_ram_bytes = 1;
    ref.has_turns = false;
    r = json::parse(BuildRunRecordJson(Inputs(runner), m, ref));
    CHECK_EQ(r.at("status").get<std::string>(), std::string("ok"));
    CHECK(!r.at("metrics").contains("der"));
    CHECK_EQ(r.at("metrics").at("hypothesis_speakers").get<int>(), 2);
  }

  // The executable accepts '-' as "no reference" for a diarization run.
  {
    const std::string cmd = "\"" + exe + "\" fake-diarize \"" + wav + "\" - --results-dir \"" +
                            (dir / "results").string() + "\" > \"" + (dir / "out.txt").string() + "\"";
    CHECK_EQ(std::system(cmd.c_str()), 0);
  }

#ifdef TINTO_BENCH_HAVE_SHERPA
  if (argc >= 6) {
    // Real sherpa pipeline on the tone control. Tones are not speech, so separation is not
    // asserted; this only proves the runner loads the models, runs and returns well-formed turns.
    SherpaSpec spec;
    spec.segmentation_model = argv[4];
    spec.embedding_model = argv[5];
    spec.threads = 2;
    const auto runner = MakeSherpaRunner(spec);
    const Measurement m = Measure(*runner, wav);
    CHECK(m.ok);
    if (!m.ok) std::cerr << "sherpa error: " << m.error << "\n";
    for (const auto& t : m.turns) CHECK(t.end > t.start && t.start >= 0);
    std::cout << "sherpa on tones: " << m.turns.size() << " turns, peak RAM "
              << m.peak_ram_bytes / (1024 * 1024) << " MB\n";
  }
#endif
  return g_failures == 0 ? 0 : 1;
}

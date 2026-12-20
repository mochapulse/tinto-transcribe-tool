#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

#include "bench/metrics.hpp"
#include "bench/results.hpp"
#include "bench/runner.hpp"
#include "bench/sha256.hpp"
#include "check.hpp"
#include "json.hpp"

using namespace tinto::bench;
namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr std::int64_t kMb = 1024 * 1024;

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

Candidate C(const char* id, const char* status, double quality, double rtf, std::int64_t size) {
  Candidate c;
  c.run_id = id;
  c.model_id = id;
  c.status = status;
  c.quality = quality;
  c.rtf = rtf;
  c.model_size_bytes = size;
  return c;
}

Hardware Hw() {
  Hardware h;
  h.cpu = "Test CPU";
  h.threads = 8;
  h.ram_gb = 16;
  h.gpu = "Test GPU";
  h.accel = "cuda";
  h.vram_mb = 4096;
  return h;
}

void TestFitGate() {
  // 80% of 1000 MB free RAM is 800 MB.
  CHECK(FitGate(800 * kMb, 1000 * kMb, false, 0, 0).ok);
  const FitResult ram = FitGate(801 * kMb, 1000 * kMb, false, 0, 0);
  CHECK(!ram.ok);
  CHECK(ram.reason.find("RAM") != std::string::npos);
  // 80% of 4000 MB free VRAM is 3200 MB.
  CHECK(FitGate(1, 1000 * kMb, true, 3200, 4000).ok);
  const FitResult vram = FitGate(1, 1000 * kMb, true, 3201, 4000);
  CHECK(!vram.ok);
  CHECK(vram.reason.find("VRAM") != std::string::npos);
  // VRAM not measured: not gated. Unknown free RAM: not gated.
  CHECK(FitGate(1, 1000 * kMb, false, 99999, 4000).ok);
  CHECK(FitGate(99999 * kMb, 0, false, 0, 0).ok);
}

void TestSelection() {
  // Best WER is A (0.200); tolerance 5% means up to 0.210. B (0.205) is in and faster than A.
  // C (0.250) is out of tolerance even though it is the fastest. D (0.100) does not fit.
  // F failed. B wins by speed.
  {
    const std::vector<Candidate> cs = {C("A", "ok", 0.200, 1.00, 100), C("B", "ok", 0.205, 0.50, 300),
                                       C("C", "ok", 0.250, 0.10, 50),  C("D", "does-not-fit", 0.100, 0.10, 900),
                                       C("F", "error", 0.0, 0.0, 10)};
    const Selection s = Select(cs);
    CHECK_EQ(s.index, 1);
    CHECK_EQ(s.rule, std::string("fastest-within-tolerance"));
  }
  // Tie: E and B have the same WER band and the same RTF; the smaller model (E) wins.
  {
    const std::vector<Candidate> cs = {C("B", "ok", 0.205, 0.50, 300), C("E", "ok", 0.200, 0.50, 200),
                                       C("A", "ok", 0.200, 1.00, 100)};
    const Selection s = Select(cs);
    CHECK_EQ(s.index, 1);
    CHECK_EQ(s.rule, std::string("tie-smaller-model"));
  }
  // Just outside the tolerance: 0.2101 > 0.2 * 1.05 -> not eligible, best-quality wins.
  {
    const std::vector<Candidate> cs = {C("A", "ok", 0.200, 1.00, 100), C("B", "ok", 0.2101, 0.01, 50)};
    const Selection s = Select(cs);
    CHECK_EQ(s.index, 0);
    CHECK_EQ(s.rule, std::string("best-quality"));
  }
  // Exactly on the tolerance edge is still eligible: 0.21 <= 0.2 * 1.05.
  {
    const std::vector<Candidate> cs = {C("A", "ok", 0.200, 1.00, 100), C("B", "ok", 0.210, 0.50, 50)};
    CHECK_EQ(Select(cs).index, 1);
  }
  // Only one fits; and none fit.
  {
    const std::vector<Candidate> one = {C("D", "does-not-fit", 0.1, 0.1, 1), C("A", "ok", 0.4, 2.0, 1)};
    const Selection s = Select(one);
    CHECK_EQ(s.index, 1);
    CHECK_EQ(s.rule, std::string("only-fitting-candidate"));
    const std::vector<Candidate> none = {C("D", "does-not-fit", 0.1, 0.1, 1)};
    CHECK_EQ(Select(none).index, -1);
    CHECK_EQ(Select(none).rule, std::string("none-fit"));
    CHECK_EQ(Select({}).index, -1);
  }
}

void TestFakeRunnerResultsFile(const fs::path& dir) {
  const std::string wav = (dir / "audio.wav").string();
  const std::string model = (dir / "model.bin").string();
  WriteWav(wav, 2);
  { std::ofstream(model, std::ios::binary) << "weights"; }

  FakeSpec spec;
  spec.run_delay_ms = 250;
  spec.name = "fake";
  spec.model = {"fake/tiny", model, 7};
  spec.transcript.text = "hola mundo usamos el cloud";
  spec.transcript.segments = {{0.0, 1.0, "hola mundo"}, {1.0, 2.0, "usamos el cloud"}};
  FakeRunner runner(spec);

  RunInputs in;
  in.hardware = Hw();
  in.tinto_version = "9.9.9";
  in.git_commit = "abc123";
  in.runner = runner.Name();
  in.task = runner.GetTask();
  in.audio_name = "audio.wav";
  in.audio_sha256 = Sha256FileHex(wav);
  in.reference_sha256 = Sha256Hex("hola mundo usamos el clown");
  in.model = runner.Model();
  in.model_file_sha256 = Sha256FileHex(model);
  in.settings = runner.Settings();
  in.started_utc = UtcNowIso();
  const Measurement m = Measure(runner, wav);
  in.finished_utc = UtcNowIso();
  in.run_id = MakeRunId("seed");
  CHECK(m.ok);
  CHECK_NEAR(m.audio_sec, 2.0, 1e-9);

  Reference ref;
  ref.text = "hola mundo usamos el clown";  // 5 words; the fake output differs by one
  const std::string record = BuildRunRecordJson(in, m, ref);
  std::string path, error;
  const std::string root = (dir / "results").string();
  CHECK(WriteRun(root, in.hardware, in.run_id, record, &path, &error));

  std::string text;
  CHECK(ReadFile(path, &text));
  const json r = json::parse(text);
  CHECK_EQ(r.at("schema_version").get<int>(), 1);
  CHECK_EQ(r.at("run_id").get<std::string>(), in.run_id);
  CHECK_EQ(r.at("status").get<std::string>(), std::string("ok"));
  CHECK_EQ(r.at("task").get<std::string>(), std::string("transcribe"));
  CHECK_EQ(r.at("machine_key").get<std::string>(), MachineKey(in.hardware));
  CHECK_EQ(r.at("hardware").at("cpu").get<std::string>(), std::string("Test CPU"));
  CHECK_EQ(r.at("hardware").at("threads").get<int>(), 8);
  CHECK_EQ(r.at("hardware").at("ram_gb").get<int>(), 16);
  CHECK_EQ(r.at("hardware").at("gpu").get<std::string>(), std::string("Test GPU"));
  CHECK_EQ(r.at("hardware").at("accel").get<std::string>(), std::string("cuda"));
  CHECK_EQ(r.at("hardware").at("vram_mb").get<int>(), 4096);
  CHECK_EQ(r.at("tool").at("tinto_version").get<std::string>(), std::string("9.9.9"));
  CHECK_EQ(r.at("tool").at("git_commit").get<std::string>(), std::string("abc123"));
  CHECK_EQ(r.at("tool").at("normalization").get<std::string>(), std::string("norm-v1"));
  CHECK(!r.at("timestamps").at("started_utc").get<std::string>().empty());
  CHECK(!r.at("timestamps").at("finished_utc").get<std::string>().empty());
  CHECK_EQ(r.at("inputs").at("audio_sha256").get<std::string>(), Sha256FileHex(wav));
  CHECK_EQ(r.at("inputs").at("model").at("file_sha256").get<std::string>(), Sha256Hex("weights"));
  CHECK_EQ(r.at("inputs").at("model").at("id").get<std::string>(), std::string("fake/tiny"));
  CHECK(r.at("inputs").at("settings").contains("fake"));
  // WER: 1 substitution (clown vs cloud) over 5 reference words.
  CHECK_NEAR(r.at("metrics").at("wer").get<double>(), 0.2, 1e-12);
  // English terms in the reference: "clown" is not in the lexicon -> no English tokens.
  CHECK(r.at("metrics").at("english_term_error_rate").is_null());
  CHECK(r.at("metrics").contains("rtf"));
  CHECK(r.at("metrics").contains("load_sec"));
  CHECK(r.at("metrics").contains("wall_sec"));
  CHECK(r.at("metrics").at("peak_ram_mb").get<double>() > 0);
  CHECK(r.at("metrics").contains("peak_vram_mb"));
  // The generated record persists the real sampler output, including unavailable readings.
  const auto& utilization = r.at("metrics").at("gpu_utilization");
  CHECK_EQ(utilization.size(), m.gpu_utilization.size());
  CHECK(!utilization.empty());
  for (std::size_t i = 0; i < utilization.size(); ++i) {
    CHECK_EQ(utilization.at(i).at("elapsed_ms").get<std::int64_t>(), m.gpu_utilization[i].first);
    if (m.gpu_utilization[i].second < 0) CHECK(utilization.at(i).at("percent").is_null());
    else CHECK_EQ(utilization.at(i).at("percent").get<int>(), m.gpu_utilization[i].second);
  }
  CHECK(r.at("fit").at("ok").get<bool>());
  CHECK_EQ(r.at("output").at("segments").size(), std::size_t(2));
  CHECK_EQ(r.at("output").at("text").get<std::string>(), spec.transcript.text);

  // Immutability: the same run id is refused and the file is untouched.
  CHECK(!WriteRun(root, in.hardware, in.run_id, "{\"replaced\":true}", &path, &error));
  std::string again;
  CHECK(ReadFile(path.empty() ? (fs::path(root) / MachineKey(in.hardware) / "runs" / (in.run_id + ".json")).string() : path, &again));
  CHECK_EQ(again, text);

  // A second run adds a file; `latest` is only a pointer to the newest.
  RunInputs in2 = in;
  in2.run_id = MakeRunId("seed2");
  CHECK(in2.run_id != in.run_id);
  CHECK(WriteRun(root, in.hardware, in2.run_id, BuildRunRecordJson(in2, m, ref), &path, &error));
  const fs::path machine_dir = fs::path(root) / MachineKey(in.hardware);
  std::string latest;
  CHECK(ReadFile((machine_dir / "latest.json").string(), &latest));
  CHECK_EQ(json::parse(latest).at("run_id").get<std::string>(), in2.run_id);
  CHECK(fs::exists(machine_dir / "runs" / (in.run_id + ".json")));
  CHECK(fs::exists(machine_dir / "machine.json"));

  // A run whose peak RAM is above 80% of free RAM is recorded as does-not-fit (and never selected).
  Measurement big = m;
  big.free_ram_bytes = 1000 * kMb;
  big.peak_ram_bytes = 900 * kMb;
  RunInputs in3 = in;
  in3.run_id = MakeRunId("seed3");
  in3.model.id = "fake/huge";
  CHECK(WriteRun(root, in.hardware, in3.run_id, BuildRunRecordJson(in3, big, ref), &path, &error));
  const auto candidates = LoadCandidates(root, MachineKey(in.hardware), Task::kTranscribe);
  CHECK_EQ(candidates.size(), std::size_t(3));
  int does_not_fit = 0;
  for (const auto& c : candidates) {
    if (c.status == "does-not-fit") ++does_not_fit;
  }
  CHECK_EQ(does_not_fit, 1);
  const Selection s = Select(candidates);
  CHECK(s.index >= 0);
  CHECK(candidates[static_cast<std::size_t>(s.index)].status == "ok");

  // A failing runner produces an "error" record, not an exception.
  FakeSpec failing = spec;
  failing.fail_on_load = true;
  FakeRunner broken(failing);
  const Measurement bm = Measure(broken, wav);
  CHECK(!bm.ok);
  RunInputs in4 = in;
  in4.run_id = MakeRunId("seed4");
  const json e = json::parse(BuildRunRecordJson(in4, bm, ref));
  CHECK_EQ(e.at("status").get<std::string>(), std::string("error"));
  CHECK_EQ(e.at("error").get<std::string>(), std::string("fake load failure"));
}

void TestFakeDiarizeRecord(const fs::path& dir) {
  const std::string wav = (dir / "audio.wav").string();
  FakeSpec spec;
  spec.task = Task::kDiarize;
  spec.name = "fake-diarize";
  spec.turns = {{0, 10, "X"}, {10, 15, "Y"}, {15, 20, "X"}};
  FakeRunner runner(spec);
  RunInputs in;
  in.hardware = Hw();
  in.runner = runner.Name();
  in.task = Task::kDiarize;
  in.run_id = MakeRunId("d");
  Reference ref;
  ref.turns = {{0, 10, "A"}, {10, 20, "B"}};
  const Measurement m = Measure(runner, wav);
  CHECK(m.ok);
  const json r = json::parse(BuildRunRecordJson(in, m, ref));
  CHECK_NEAR(r.at("metrics").at("der").get<double>(), 0.25, 1e-9);
  CHECK_EQ(r.at("metrics").at("speaker_count_error").get<int>(), 0);
  CHECK_EQ(r.at("output").at("turns").size(), std::size_t(3));
  Candidate c;
  CHECK(ParseCandidate(r.dump(), &c));
  CHECK_NEAR(c.quality, 0.25, 1e-9);
  // Different hardware -> different machine key; same hardware -> same key.
  Hardware other = Hw();
  other.threads = 16;
  CHECK(MachineKey(other) != MachineKey(Hw()));
  CHECK_EQ(MachineKey(Hw()), MachineKey(Hw()));
}

void TestWeightsFitAndPreloadDoesNotFit(const fs::path& dir) {
  // CPU: weights judged against free RAM; GPU: against free VRAM.
  CHECK(WeightsFit(800 * kMb, false, 1000 * kMb, false, 0).ok);
  const FitResult ram = WeightsFit(801 * kMb, false, 1000 * kMb, false, 0);
  CHECK(!ram.ok);
  CHECK(ram.reason.find("RAM") != std::string::npos);
  CHECK(WeightsFit(3200 * kMb, true, 1, true, 4000).ok);
  const FitResult vram = WeightsFit(3201 * kMb, true, 1, true, 4000);
  CHECK(!vram.ok);
  CHECK(vram.reason.find("VRAM") != std::string::npos);
  CHECK(WeightsFit(99999 * kMb, true, 1, false, 0).ok);  // VRAM unknown: not gated

  // A runner that refuses the model in Load() is recorded as does-not-fit, never as error,
  // and the process does not crash.
  const std::string wav = (dir / "dnf.wav").string();
  WriteWav(wav, 2);
  FakeSpec spec;
  spec.does_not_fit_reason = "model weights on CPU: too large";
  spec.model = {"fake/big", "", 123};
  FakeRunner runner(spec);
  const Measurement m = Measure(runner, wav);
  CHECK(!m.ok);
  CHECK(m.does_not_fit);
  RunInputs in;
  in.hardware = Hw();
  in.runner = "fake";
  in.task = Task::kTranscribe;
  in.model = spec.model;
  in.run_id = "20261218T000000Z-deadbeef";
  Reference ref;
  ref.text = "hola";
  const std::string record = BuildRunRecordJson(in, m, ref);
  const json j = json::parse(record);
  CHECK_EQ(j.at("status").get<std::string>(), std::string("does-not-fit"));
  CHECK(!j.at("fit").at("ok").get<bool>());
  CHECK(j.at("fit").at("reason").get<std::string>().find("too large") != std::string::npos);
  Candidate c;
  CHECK(ParseCandidate(record, &c));
  CHECK_EQ(c.status, std::string("does-not-fit"));
  // It is listed but never selected, even when it is the only candidate.
  CHECK_EQ(Select({c}).index, -1);

  // Unchanged behaviour: a runner that throws something else is still an error.
  FakeSpec failing;
  failing.fail_on_load = true;
  FakeRunner failing_runner(failing);
  const Measurement e = Measure(failing_runner, wav);
  CHECK(!e.ok);
  CHECK(!e.does_not_fit);
}

}  // namespace

int main(int, char** argv) {
  const fs::path dir = fs::path(argv[1]);
  fs::remove_all(dir);
  fs::create_directories(dir);
  TestFitGate();
  TestSelection();
  TestFakeRunnerResultsFile(dir);
  TestWeightsFitAndPreloadDoesNotFit(dir);
  TestFakeDiarizeRecord(dir);
  fs::remove_all(dir);
  TEST_MAIN_END();
}

// Diarize stage and alignment tests with a synthetic diarizer that returns known
// speaker turns: labelling, alignment re-run on a changed transcript, checkpoint
// and resume equal to an uninterrupted run, corrupt audio.wav handling, locks.
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "tinto/align.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"
#include "tinto/storage.hpp"

namespace fs = std::filesystem;
using namespace tinto;

namespace {
int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}
void SetHome(const std::string& dir) {
#ifdef _WIN32
  _putenv_s("TINTO_HOME", dir.c_str());
#else
  setenv("TINTO_HOME", dir.c_str(), 1);
#endif
}
std::string Slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
void Spit(const fs::path& p, const std::string& text) {
  std::ofstream(p, std::ios::binary) << text;
}

constexpr std::uint64_t kRate = 16000;
constexpr double kSeconds = 40.0;

// Known truth: cluster ids 7 and 3 alternate every 10 s (A, B, A, B).
std::vector<SpeakerTurn> Truth() {
  return {{0, 10, 7}, {10, 20, 3}, {20, 30, 7}, {30, 40, 3}};
}

class FakeDiarizer : public IDiarizer {
 public:
  explicit FakeDiarizer(bool incremental, std::string model = "fake-diarizer-1")
      : incremental_(incremental), model_(std::move(model)) {}
  std::string ModelId() const override { return model_; }
  bool SupportsIncremental() const override { return incremental_; }
  std::optional<std::vector<SpeakerTurn>> Diarize(
      const std::vector<float>&, const std::function<bool(double)>& progress) override {
    ++calls;
    for (double p : {10.0, 50.0, 40.0, 90.0}) {  // 40 goes backwards on purpose
      if (!progress(p)) return std::nullopt;
    }
    return Truth();
  }
  std::vector<SpeakerTurn> Process(const std::vector<float>&, std::uint64_t from,
                                   std::uint64_t to, std::string& state) override {
    ++calls;
    state += "x";
    std::vector<SpeakerTurn> out;
    for (auto t : Truth()) {
      const double a = std::max(t.start_sec, double(from) / kRate);
      const double b = std::min(t.end_sec, double(to) / kRate);
      if (b > a) out.push_back({a, b, t.cluster});
    }
    return out;
  }
  int calls = 0;

 private:
  bool incremental_;
  std::string model_;
};

// A finished recording: 40 s of audio, record stage complete, watermark set.
std::string MakeJob(bool complete = true) {
  Job job;
  if (!jobs::CreateJob(job)) return "";
  WavWriter wav;
  const auto path = (jobs::JobDir(job.id) / "audio.wav").string();
  if (!wav.Open(path, kRate, 1)) return "";
  std::vector<float> samples(static_cast<std::size_t>(kSeconds * kRate));
  for (std::size_t i = 0; i < samples.size(); ++i) samples[i] = 0.1f * float((i * 7) % 13) / 13;
  wav.Write(samples.data(), samples.size());
  wav.Commit();
  wav.Close();
  auto loaded = jobs::LoadJob(job.id);
  loaded->committed_frames = samples.size();
  TransitionStage(*loaded, Stage::kRecord, JobState::kRunning);
  if (complete) TransitionStage(*loaded, Stage::kRecord, JobState::kComplete);
  jobs::SaveJob(*loaded);
  return job.id;
}

const std::string kTranscript =
    "# Transcript\n\n"
    "**[00:00:01.000 — 00:00:05.000]**\nhello from the first speaker\n\n"
    "**[00:00:12.000 — 00:00:18.000]**\nreply from the second speaker\n\n";
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const fs::path home = argv[1];
  fs::remove_all(home);
  fs::create_directories(home);
  SetHome(home.string());

  Check(Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "sha256 of abc");
  Check(Sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "sha256 of empty");

  // 1. Fake diarizer, whole audio: turns published, versioned run, latest pointer.
  std::string uninterrupted_turns;
  {
    const auto id = MakeJob();
    Check(!id.empty(), "make job");
    FakeDiarizer fake(false);
    const auto r = RunDiarizeStage(id, fake);
    Check(r.ok && r.state == JobState::kComplete, "whole-audio run completes: " + r.error);
    Check(fake.calls == 1, "diarizer called once");
    const auto job = jobs::LoadJob(id);
    Check(job && job->diarize.state == JobState::kComplete && job->diarize.percent == 100.0,
          "stage complete at 100%");
    Check(job && job->diarization_model == "fake-diarizer-1", "model recorded in job.json");
    Check(job && job->transcribe.state == JobState::kPending, "transcribe untouched");
    const auto latest = LatestDiarizeRun(id);
    Check(latest && *latest == r.run_id, "latest points to the run");
    const auto dir = DiarizeDir(id) / r.run_id;
    const auto meta = Slurp(dir / "meta.json");
    for (const char* key : {"audio_sha256", "fake-diarizer-1", "tinto_version", "started",
                            "finished", "settings"}) {
      Check(meta.find(key) != std::string::npos, std::string("meta has ") + key);
    }
    Check(!fs::exists(dir / "checkpoint.json"), "checkpoint removed after publish");
    const auto turns = LoadRunTurns(id, r.run_id);
    Check(turns && turns->size() == 4 && (*turns)[1].cluster == 3, "turns.json round trip");

    // Alignment: labels follow the known speakers, never touches the diarizer.
    Spit(home / "t1.md", kTranscript);
    const auto a = AlignFile(id, (home / "t1.md").string());
    Check(a.ok && a.changed && a.speakers == 2 && a.labeled_segments == 2,
          "align labels both segments: " + a.error);
    const auto aligned = Slurp(a.aligned_path);
    const auto p1 = aligned.find("hello from the first");
    const auto h1 = aligned.rfind("Speaker 1", p1);
    const auto h2 = aligned.find("Speaker 2", p1);
    Check(h1 != std::string::npos && h2 != std::string::npos &&
              aligned.find("Speaker 1") < p1 && h2 > p1,
          "first segment is Speaker 1, second is Speaker 2");
    Check(aligned.find("Unknown speaker") == std::string::npos, "no unknown speaker");
    Check(fake.calls == 1, "alignment did not rerun the diarizer");

    // Same transcript: nothing rewritten. Changed transcript: re-aligned.
    const auto same = AlignFile(id, (home / "t1.md").string());
    Check(same.ok && !same.changed, "unchanged transcript is not realigned");
    Spit(home / "t1.md", kTranscript +
                             "**[00:00:21.000 — 00:00:25.000]**\nfirst speaker again\n\n");
    const auto again = AlignFile(id, (home / "t1.md").string());
    Check(again.ok && again.changed && again.labeled_segments == 3,
          "changed transcript is realigned");
    Check(Slurp(again.aligned_path).find("first speaker again") != std::string::npos,
          "aligned.md has the new segment");
    Check(fake.calls == 1, "second alignment did not rerun the diarizer either");
    Check(!AlignFile(id, (home / "missing.md").string()).ok, "missing transcript fails");

    // A second run is a new immutable run; the first one stays.
    FakeDiarizer second(false, "fake-diarizer-2");
    const auto r2 = RunDiarizeStage(id, second);
    Check(r2.ok && r2.run_id != r.run_id, "rerun makes a new run id");
    Check(fs::exists(dir / "turns.json"), "previous run is kept");
    const auto latest2 = LatestDiarizeRun(id);
    Check(latest2 && *latest2 == r2.run_id, "latest moved to the new run");
    uninterrupted_turns = TurnsToJson(*LoadRunTurns(id, r.run_id));
  }

  // 2. Checkpoint/resume equals an uninterrupted incremental run.
  {
    DiarizeOptions opts;
    opts.chunk_frames = 7 * kRate;  // chunks deliberately not aligned with turns
    const auto idA = MakeJob();
    FakeDiarizer straight(true);
    const auto full = RunDiarizeStage(idA, straight, opts);
    Check(full.ok, "incremental uninterrupted run: " + full.error);
    Check(straight.calls == 6, "40 s in 7 s chunks is 6 steps");

    const auto idB = MakeJob();
    FakeDiarizer first(true);
    DiarizeOptions stop_opts = opts;
    stop_opts.cancel = [&] { return first.calls >= 2; };
    const auto part = RunDiarizeStage(idB, first, stop_opts);
    Check(!part.ok && part.state == JobState::kPaused, "cancel pauses the stage");
    auto job = jobs::LoadJob(idB);
    Check(job && job->diarize.state == JobState::kPaused && !job->diarize.checkpoint.empty(),
          "paused with a checkpoint in job.json");
    const double paused_percent = job ? job->diarize.percent : -1;
    Check(paused_percent > 0 && paused_percent < 100, "partial progress recorded");
    Check(!LatestDiarizeRun(idB), "no latest pointer before completion");

    FakeDiarizer second(true);
    const auto resumed = RunDiarizeStage(idB, second, opts);
    Check(resumed.ok && resumed.run_id == part.run_id, "resume continues the same run");
    Check(second.calls == 4, "resume does only the remaining chunks");
    const auto done = jobs::LoadJob(idB);
    Check(done && done->diarize.state == JobState::kComplete, "resumed run completes");
    Check(TurnsToJson(resumed.turns) == TurnsToJson(full.turns),
          "resumed turns equal the uninterrupted turns");
    Check(Slurp(DiarizeDir(idB) / resumed.run_id / "turns.json") ==
              Slurp(DiarizeDir(idA) / full.run_id / "turns.json"),
          "published turns.json is byte-identical");

    // Progress is monotonic in job.json (observed through repeated resumes).
    const auto idC = MakeJob();
    double last = 0;
    bool monotonic = true;
    for (int round = 0; round < 6; ++round) {
      FakeDiarizer f(true);
      int seen = 0;
      DiarizeOptions o = opts;
      o.cancel = [&] { return seen++ >= 1; };
      RunDiarizeStage(idC, f, o);
      const auto j = jobs::LoadJob(idC);
      if (j->diarize.percent < last) monotonic = false;
      last = j->diarize.percent;
    }
    Check(monotonic, "percent never decreases across pauses");
  }

  // 3. Whole-audio backend: cancel pauses, then a fresh run completes.
  {
    const auto id = MakeJob();
    FakeDiarizer f(false);
    DiarizeOptions o;
    o.cancel = [] { return true; };
    const auto r = RunDiarizeStage(id, f, o);
    Check(!r.ok && r.state == JobState::kPaused && f.calls == 0, "cancel before start pauses");
    FakeDiarizer g(false);
    Check(RunDiarizeStage(id, g).ok, "paused whole-audio stage can run again");
  }

  // 4. Corrupt WAV fails clearly, no retry (the diarizer never runs).
  {
    const auto id = MakeJob();
    const auto wav = jobs::JobDir(id) / "audio.wav";
    fs::resize_file(wav, fs::file_size(wav) - 4000);  // truncated vs header and watermark
    FakeDiarizer f(false);
    const auto r = RunDiarizeStage(id, f);
    Check(!r.ok && r.state == JobState::kFailed, "truncated wav fails");
    Check(r.error.find("corrupt") != std::string::npos, "error says corrupt: " + r.error);
    Check(f.calls == 0, "diarizer never ran on corrupt audio");
    const auto job = jobs::LoadJob(id);
    Check(job && job->diarize.state == JobState::kFailed &&
              job->diarize.error.find("corrupt") != std::string::npos,
          "failure recorded in job.json");
    Check(!LatestDiarizeRun(id), "no run published");
    FakeDiarizer g(false);
    Check(!RunDiarizeStage(id, g).ok && g.calls == 0, "still fails on the next attempt");

    const auto id2 = MakeJob();
    Spit(jobs::JobDir(id2) / "audio.wav", "this is not a wav file at all");
    FakeDiarizer h(false);
    const auto r2 = RunDiarizeStage(id2, h);
    Check(!r2.ok && r2.state == JobState::kFailed && r2.error.find("corrupt") != std::string::npos,
          "garbage wav fails");

    const auto id3 = MakeJob();
    auto j3 = jobs::LoadJob(id3);
    j3->committed_frames += 100;  // watermark beyond what is on disk
    jobs::SaveJob(*j3);
    FakeDiarizer k(false);
    Check(!RunDiarizeStage(id3, k).ok && k.calls == 0, "watermark beyond the file fails");
  }

  // 5. Preconditions: unfinished record, held lock, missing job.
  {
    const auto id = MakeJob(/*complete=*/false);
    // A live recorder holds the record stage.
    auto recording = jobs::StageLock::TryAcquire(id, Stage::kRecord);
    FakeDiarizer f(false);
    const auto r = RunDiarizeStage(id, f);
    Check(!r.ok && f.calls == 0 && r.error.find("record") != std::string::npos,
          "non-incremental backend needs a finished record");
    Check(jobs::LoadJob(id)->diarize.state == JobState::kPending, "stage untouched");

    FakeDiarizer inc(true);
    DiarizeOptions o;
    o.chunk_frames = 10 * kRate;
    const auto live = RunDiarizeStage(id, inc, o);
    Check(!live.ok && live.state == JobState::kPaused && inc.calls == 4 &&
              !LatestDiarizeRun(id),
          "incremental backend on a growing record pauses without publishing");
    // The recorder dies: its committed audio is all there is, for either kind of backend.
    recording.reset();
    jobs::UpdateJob(id, [](Job& j) {
      j.committed_frames = j.committed_frames / 2;
      return true;
    });
    FakeDiarizer whole(false, "other-model");
    const auto cut = RunDiarizeStage(id, whole);
    Check(cut.ok && cut.state == JobState::kComplete,
          "an interrupted recording is diarized: " + cut.error);

    const auto done = MakeJob();
    auto held = jobs::StageLock::TryAcquire(done, Stage::kDiarize);
    FakeDiarizer g(false);
    Check(!RunDiarizeStage(done, g).ok && g.calls == 0, "locked stage is refused");
    held.reset();
    Check(RunDiarizeStage(done, g).ok, "runs once the lock is released");
    FakeDiarizer m(false);
    Check(!RunDiarizeStage("no-such-job", m).ok, "missing job refused");
    Check(MakeSherpaDiarizer(home, 1, 0) == nullptr ||
              MakeSherpaDiarizer(home, 1, 0)->ModelId().rfind("sherpa-onnx", 0) == 0,
          "sherpa factory is null or a sherpa model id");
  }

  if (failures == 0) std::cout << "diarize-stage: all checks passed\n";
  return failures == 0 ? 0 : 1;
}

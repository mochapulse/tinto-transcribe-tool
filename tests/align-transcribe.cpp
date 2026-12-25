// Integration: the real transcribe stage (fake transcriber) and the real diarize
// stage (fake diarizer) over one synthetic WAV, then AlignJob on the transcribe
// run. Speaker labels must land on the segments the known turns cover.
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "tinto/align.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"
#include "tinto/storage.hpp"
#include "tinto/timemap.hpp"
#include "tinto/timestamp.hpp"
#include "tinto/transcribe_stage.hpp"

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
std::string Slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void SetZone(const char* zone) {
#ifdef _WIN32
  _putenv_s("TZ", zone);
  _tzset();
#else
  setenv("TZ", zone, 1);
  tzset();
#endif
}

constexpr std::uint64_t kRate = 16000;

class FakeTranscriber : public ITranscriber {
 public:
  Transcript Transcribe(const float*, std::size_t, std::uint32_t,
                        const CancelTranscription&) override {
    Transcript t;
    t.text = "words number " + std::to_string(++n);
    t.tokens = sentences;
    return t;
  }
  int n = 0;
  std::vector<Token> sentences;  // timed sentences of every window; none by default
};

class FakeDiarizer : public IDiarizer {
 public:
  std::string ModelId() const override { return "fake-diarizer"; }
  std::optional<std::vector<SpeakerTurn>> Diarize(
      const std::vector<float>&, const std::function<bool(double)>&) override {
    return std::vector<SpeakerTurn>{{0, 10, 5}, {10, 20, 9}, {20, 30, 5}, {30, 40, 9}};
  }
};
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  fs::remove_all(argv[1]);
  fs::create_directories(argv[1]);
#ifdef _WIN32
  _putenv_s("TINTO_HOME", argv[1]);
#else
  setenv("TINTO_HOME", argv[1], 1);
#endif

  Job job;
  Check(jobs::CreateJob(job), "create job");
  const std::uint64_t frames = 40 * kRate;
  {
    WavWriter w;
    Check(w.Open((jobs::JobDir(job.id) / "audio.wav").string(), kRate, 1), "open wav");
    std::vector<float> data(frames);
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = 0.01f * float(i % 50) / 50;
    w.Write(data.data(), data.size());
    Check(w.Commit(), "commit");
    w.Close();
    TimeMap map(kRate, 1'700'000'000'000);
    map.AddChunk(0, frames);
    jobs::WriteFileAtomic(jobs::JobDir(job.id) / "timemap.json", ToJson(map));
  }
  jobs::UpdateJob(job.id, [&](Job& j) {
    j.committed_frames = frames;
    j.record.state = JobState::kComplete;
    return true;
  });

  FakeTranscriber tx;
  TranscribeOptions to;
  to.job_id = job.id;
  to.model_id = "fake-model";
  to.window_frames = 10 * kRate;  // one segment per 10 s window
  to.poll_interval = std::chrono::milliseconds(2);
  SetZone("UTC0");
  const auto tr = RunTranscribeStage(tx, to);
  Check(tr.state == JobState::kComplete, "transcribe completes: " + tr.error);

  // Alignment before any diarize run is a clear error.
  Check(!AlignJob(job.id).ok, "no diarize run yet");

  FakeDiarizer fd;
  Check(RunDiarizeStage(job.id, fd).ok, "diarize completes");

  SetZone("COT5");
  Check(time::FormatLocal(1'700'000'010'000) == "2023-11-14T17:13:30.000-05:00",
        "alignment process uses a different time zone");
  const auto a = AlignJob(job.id);  // latest transcribe run, latest diarize run
  Check(a.ok && a.changed, "align real transcribe output: " + a.error);
  Check(a.speakers == 2 && a.labeled_segments == 4, "four segments, two speakers");
  const auto md = Slurp(a.aligned_path);
  const auto transcript = Slurp(jobs::JobDir(job.id) / "transcribe" / tr.run_id / "transcript.md");
  const auto rendered = "00:10 into the meeting (2023-11-14T22:13:30.000+00:00)";
  Check(md.find(rendered) != std::string::npos && transcript.find(rendered) != std::string::npos,
        "transcript and aligned output show the same local instant and meeting offset");
  auto line_of = [&](const std::string& text) {
    const auto at = md.find(text);
    if (at == std::string::npos) return std::string();
    const auto head = md.rfind("**[", at);
    return md.substr(head, md.find('\n', head) - head);
  };
  // Cluster 5 speaks first, so it becomes Speaker 1 and cluster 9 Speaker 2.
  Check(line_of("words number 1").find("Speaker 1") != std::string::npos &&
            line_of("words number 1").find("00:00:00.000") != std::string::npos,
        "segment 1 -> Speaker 1");
  Check(line_of("words number 2").find("Speaker 2") != std::string::npos, "segment 2 -> Speaker 2");
  Check(line_of("words number 3").find("Speaker 1") != std::string::npos, "segment 3 -> Speaker 1");
  Check(line_of("words number 4").find("Speaker 2") != std::string::npos, "segment 4 -> Speaker 2");

  // Idempotent; explicit run ids give the same result.
  Check(!AlignJob(job.id, tr.run_id, a.run_id).changed, "second alignment is a no-op");
  Check(!AlignJob(job.id, "no-such-run").ok, "unknown transcribe run fails");

  // A newer transcript run (text changed) re-aligns without a new diarize run.
  // The stage does not start a second run on a complete job, so publish one the
  // way a later transcribe run would: a new run dir and the `latest` pointer.
  const auto tdir = jobs::JobDir(job.id) / "transcribe";
  fs::copy(tdir / tr.run_id, tdir / "run-2", fs::copy_options::recursive);
  const auto legacy_segments = tdir / "run-2" / "segments.json";
  const std::string legacy = R"json({"segments":[
    {"start_frame":0,"end_frame":160000,"wav_sec":0.0,"session_sec":0.0,"utc_ms":1700000000000,"text":"words changed 1"},
    {"start_frame":160000,"end_frame":320000,"wav_sec":10.0,"session_sec":10.0,"utc_ms":1700000010000,"text":"words number 2"}
  ]})json";
  jobs::WriteFileAtomic(legacy_segments, legacy);
  jobs::WriteFileAtomic(tdir / "latest", "run-2\n");
  const auto b = AlignJob(job.id);
  Check(b.ok && b.changed && Slurp(b.aligned_path).find("words changed 1") != std::string::npos,
        "alignment follows the newest transcript");
  Check(Slurp(b.aligned_path).find("00:10 into the meeting (22:13:30 UTC)") != std::string::npos,
        "legacy segment preserves the original UTC heading");
  Check(Slurp(legacy_segments) == legacy, "legacy segment data is untouched");
  Check(LatestDiarizeRun(job.id) == a.run_id, "diarize run untouched");

  // Sentences: each is labelled on its own, equal neighbours of a window join,
  // and their times are offset by the window's place in audio.wav.
  FakeTranscriber timed;
  timed.sentences = {{" first.", 0.0, 3.0}, {" second.", 3.0, 6.0}, {" third.", 12.0, 16.0},
                     {" \t", 16.0, 17.0}, {" fourth.", 17.0, 99.0}};
  to.window_frames = 20 * kRate;
  jobs::UpdateJob(job.id, [&](Job& j) {
    j.transcribe = StageStatus{};
    return true;
  });
  const auto again = RunTranscribeStage(timed, to);
  Check(again.state == JobState::kComplete, "timed transcribe completes: " + again.error);
  const auto timed_dir = jobs::JobDir(job.id) / "transcribe" / again.run_id;
  const auto stored = Slurp(timed_dir / "segments.json");
  Check(stored.find("\"sentences\"") != std::string::npos, "sentences are stored");
  // Second window (20-40 s): its third sentence starts at 32 s, its last ends at the window end.
  Check(stored.find("\"end_frame\": 640000") != std::string::npos &&
            stored.find("\"start_frame\": 512000") != std::string::npos,
        "sentence frames are absolute and clamped to their window");
  const auto c = AlignJob(job.id);
  Check(c.ok, "align sentences: " + c.error);
  const auto by_sentence = Slurp(c.aligned_path);
  // Turns: 0-10 s Speaker 1, 10-20 s Speaker 2, 20-30 s Speaker 1, 30-40 s Speaker 2.
  Check(by_sentence.find("**[00:00:00.000 — 00:00:06.000] · Speaker 1**") != std::string::npos &&
            by_sentence.find("\n\nfirst. second.\n") != std::string::npos,
        "neighbouring sentences of one speaker form one block");
  Check(by_sentence.find("**[00:00:12.000 — 00:00:20.000] · Speaker 2**") != std::string::npos,
        "a sentence gets its own speaker inside a window");
  Check(by_sentence.find("00:12 into the meeting") != std::string::npos,
        "a block shows the meeting time of its first sentence");
  Check(by_sentence.find("words number") == std::string::npos, "no window block beside sentences");

  if (failures == 0) std::cout << "align-transcribe: all checks passed\n";
  return failures == 0 ? 0 : 1;
}

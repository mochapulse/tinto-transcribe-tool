// Transcribe stage tests (T4, T5). A deterministic fake transcriber replaces
// whisper: every sample encodes its WAV frame index (value = frame * 1e-6), so a
// window's text names exactly which frames the stage fed to it.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "json.hpp"
#include "tinto/align.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/job_store.hpp"
#include "tinto/timestamp.hpp"
#include "tinto/job_update.hpp"
#include "tinto/storage.hpp"
#include "tinto/timemap.hpp"
#include "tinto/transcribe_stage.hpp"

namespace fs = std::filesystem;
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

using namespace tinto;
using json = nlohmann::json;

constexpr std::uint64_t kWindow = 16000;  // 1 s windows keep the fixtures small
constexpr std::uint64_t kTotal = 88000;   // 5.5 windows -> 6 windows, the last short

long FrameOf(float sample) { return std::lround(static_cast<double>(sample) * 1e6); }

// Text names the first and last frame of the window it received.
class FakeTranscriber : public ITranscriber {
 public:
  Transcript Transcribe(const float* samples, std::size_t count, std::uint32_t,
                        const CancelTranscription&) override {
    std::lock_guard<std::mutex> g(m);
    const long first = FrameOf(samples[0]);
    const long last = FrameOf(samples[count - 1]);
    starts.push_back(first);
    float peak = 0.0f;
    for (std::size_t i = 0; i < count; ++i) peak = std::max(peak, samples[i]);
    if (peak > 1.0f) saw_sentinel = true;
    if (on_call) on_call(first, last);
    Transcript t;
    t.text = "w" + std::to_string(first) + "-" + std::to_string(last);
    t.backend = backend;
    t.tokens = tokens;
    return t;
  }
  std::vector<Token> tokens;  // timed sentences returned for every window
  std::string backend = "CPU";
  std::mutex m;
  std::vector<long> starts;
  bool saw_sentinel = false;
  std::function<void(long, long)> on_call;
};

// Writes audio.wav for `frames` frames (frame value encodes its index; frames
// from `sentinel_from` on hold 9.0), commits the header and a time map.
void MakeAudio(const std::string& id, std::uint64_t frames, std::uint64_t sentinel_from = ~0ull) {
  WavWriter w;
  Check(w.Open((jobs::JobDir(id) / "audio.wav").string(), 16000, 1), "open wav");
  std::vector<float> data(frames);
  for (std::uint64_t i = 0; i < frames; ++i) {
    data[i] = i >= sentinel_from ? 9.0f : static_cast<float>(i) * 1e-6f;
  }
  w.Write(data.data(), data.size());
  Check(w.Commit(), "commit wav");
  w.Close();
  TimeMap map(16000, 1'700'000'000'000);
  map.AddChunk(160000, frames);  // speech starts 10 s into the meeting
  Check(jobs::WriteFileAtomic(jobs::JobDir(id) / "timemap.json", ToJson(map)), "timemap");
}

std::string NewJob(std::uint64_t watermark, JobState record) {
  Job job;
  Check(jobs::CreateJob(job), "create job");
  jobs::UpdateJob(job.id, [&](Job& j) {
    j.committed_frames = watermark;
    j.record.state = record;
    return true;
  });
  return job.id;
}

std::string Slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream b;
  b << in.rdbuf();
  return b.str();
}

json SegmentsOf(const std::string& id, const std::string& run) {
  return json::parse(Slurp(jobs::JobDir(id) / "transcribe" / run / "segments.json"))["segments"];
}

TranscribeOptions Opts(const std::string& id) {
  TranscribeOptions o;
  o.job_id = id;
  o.model_id = "fake-model";
  o.window_frames = kWindow;
  o.poll_interval = std::chrono::milliseconds(2);
  return o;
}

void TestSha() {
  const fs::path f = jobs::JobsDir() / "abc.txt";
  fs::create_directories(f.parent_path());
  std::ofstream(f, std::ios::binary) << "abc";
  Check(Sha256Prefix(f, 3) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "sha256 of abc");
  Check(Sha256Prefix(f, 4).empty(), "sha256 prefix longer than the file is empty");
}

void TestPercent() {
  Check(TranscribePercent(0, 0, false, 0) == 0.0, "no audio yet is 0");
  Check(TranscribePercent(500, 1000, false, 0) == 50.0, "against the watermark while recording");
  Check(TranscribePercent(1000, 1000, false, 0) < 100.0, "caught up while recording is below 100");
  Check(TranscribePercent(100, 1000, false, 60.0) == 60.0, "never decreases");
  Check(TranscribePercent(500, 1000, true, 0) == 50.0, "against the total when complete");
  Check(TranscribePercent(999, 1000, true, 0) < 100.0, "complete but unfinished is below 100");
  Check(TranscribePercent(1000, 1000, true, 0) == 100.0, "100 when complete and consumed");
  Check(TranscribePercent(0, 0, true, 0) == 100.0, "an empty complete record is 100");
}

void TestUninterruptedAndResume() {
  // Reference: one uninterrupted run.
  const auto ref_id = NewJob(kTotal, JobState::kComplete);
  MakeAudio(ref_id, kTotal);
  FakeTranscriber ref_tx;
  std::vector<double> ref_progress;
  auto ro = Opts(ref_id);
  ro.on_progress = [&](double p) { ref_progress.push_back(p); };
  const auto ref = RunTranscribeStage(ref_tx, ro);
  Check(ref.state == JobState::kComplete, "uninterrupted run completes: " + ref.error);
  Check(ref_tx.starts.size() == 6, "six windows");
  const auto ref_segments = SegmentsOf(ref_id, ref.run_id);
  Check(ref_segments.size() == 6, "six segments");
  Check(std::is_sorted(ref_progress.begin(), ref_progress.end()), "T5 percent is monotonic");
  Check(ref_progress.back() == 100.0, "T5 reaches 100 at the end");
  Check(std::count(ref_progress.begin(), ref_progress.end(), 100.0) == 1,
        "T5 100 appears only once, at the end");

  const auto job = jobs::LoadJob(ref_id);
  Check(job && job->transcribe.state == JobState::kComplete, "stage complete in job.json");
  Check(job && job->transcribe.percent == 100.0, "percent 100 in job.json");
  Check(job && job->transcription_model == "fake-model", "model recorded in job.json");
  Check(Slurp(jobs::JobDir(ref_id) / "transcribe" / "latest") == ref.run_id + "\n", "latest pointer");
  const auto meta = json::parse(Slurp(jobs::JobDir(ref_id) / "transcribe" / ref.run_id / "run.json"));
  Check(meta["model"] == "fake-model" && meta["state"] == "complete", "run.json model and state");
  Check(meta["audio_sha256"] ==
            Sha256Prefix(jobs::JobDir(ref_id) / "audio.wav", 44 + kTotal * 4),
        "run.json audio sha256");
  Check(meta.contains("tinto_version") && !meta["started"].is_null() && !meta["finished"].is_null(),
        "run.json version and timestamps");
  const auto started = time::ParseUtc(meta["started"].get<std::string>());
  Check(started && time::DirectoryName(*started) == ref.run_id,
        "transcribe run name is the local form of its UTC creation instant");
  const auto md = Slurp(jobs::JobDir(ref_id) / "transcribe" / ref.run_id / "transcript.md");
  Check(md.find("## 00:13 into the meeting (" + time::FormatLocal(1'700'000'013'000) + ")") != std::string::npos,
        "markdown heading uses the time map: " + md);

  // Interrupted run: stop after four windows, then resume.
  const auto id = NewJob(kTotal, JobState::kComplete);
  MakeAudio(id, kTotal);
  FakeTranscriber tx;
  std::vector<double> progress;
  auto o = Opts(id);
  o.on_progress = [&](double p) { progress.push_back(p); };
  o.cancel = [&] { return tx.starts.size() >= 4; };
  const auto first = RunTranscribeStage(tx, o);
  Check(first.state == JobState::kPaused, "cancel pauses the stage");
  Check(first.frames_done == 4 * kWindow, "four windows checkpointed");
  auto mid = jobs::LoadJob(id);
  Check(mid && mid->transcribe.state == JobState::kPaused, "paused in job.json");
  Check(mid && mid->transcribe.percent > 0.0 && mid->transcribe.percent < 100.0, "partial percent");
  Check(SegmentsOf(id, first.run_id).size() == 4, "partial transcript has four segments");

  o.cancel = nullptr;
  const auto second = RunTranscribeStage(tx, o);
  Check(second.state == JobState::kComplete, "resume completes: " + second.error);
  Check(second.run_id == first.run_id, "resume continues the same run");
  Check(tx.starts.size() == 6, "no window transcribed twice");
  Check(SegmentsOf(id, second.run_id) == ref_segments,
        "interrupted + resumed segments equal the uninterrupted run");
  Check(std::is_sorted(progress.begin(), progress.end()), "T5 percent monotonic across resume");

  // A completed stage is a no-op.
  FakeTranscriber again;
  const auto done = RunTranscribeStage(again, Opts(id));
  Check(done.state == JobState::kComplete && again.starts.empty(), "complete stage is not rerun");
}

void TestResumeLegacyWallTimes() {
  const auto id = NewJob(kTotal, JobState::kComplete);
  MakeAudio(id, kTotal);
  FakeTranscriber first_tx;
  auto opt = Opts(id);
  opt.cancel = [&] { return first_tx.starts.size() >= 1; };
  const auto first = RunTranscribeStage(first_tx, opt);
  Check(first.state == JobState::kPaused && first.frames_done == kWindow,
        "legacy fixture pauses after one committed window");
  const auto job_dir = jobs::JobDir(id);
  const auto run_dir = job_dir / "transcribe" / first.run_id;
  const auto segments_path = run_dir / "segments.json";
  auto legacy = json::parse(Slurp(segments_path));
  legacy["segments"][0].erase("local_time");
  Check(jobs::WriteFileAtomic(segments_path, legacy.dump()), "write legacy segment fixture");
  Check(jobs::WriteFileAtomic(run_dir / "transcript.md",
                             "# Transcript\n\n## 00:10 into the meeting (22:13:30 UTC)\n"),
        "write legacy transcript fixture");
  const auto checkpoint = jobs::LoadJob(id)->transcribe.checkpoint;

#ifdef _WIN32
  _putenv_s("TZ", "COT5");
  _tzset();
#else
  setenv("TZ", "America/Bogota", 1);
  tzset();
#endif
  opt.cancel = nullptr;
  FakeTranscriber broken;
  broken.on_call = [](long, long) { throw std::runtime_error("test inference failure"); };
  const auto failed = RunTranscribeStage(broken, opt);
  Check(failed.state == JobState::kFailed && failed.frames_done == kWindow,
        "inference failure does not consume the resumed window");
  Check(jobs::LoadJob(id)->transcribe.checkpoint == checkpoint &&
            SegmentsOf(id, first.run_id).size() == 1,
        "checkpoint and committed segment survive a failed resume");

  FakeTranscriber tx;
  const auto complete = RunTranscribeStage(tx, opt);
  Check(complete.state == JobState::kComplete && complete.run_id == first.run_id &&
            !tx.starts.empty() && tx.starts.front() == static_cast<long>(kWindow),
        "successfully resume the original run from its saved checkpoint");
  const auto transcript = Slurp(run_dir / "transcript.md");
  const std::string old_heading = "00:10 into the meeting (2023-11-14T17:13:30.000-05:00)";
  const std::string new_heading = "00:11 into the meeting (2023-11-14T17:13:31.000-05:00)";
  Check(transcript.find(old_heading) != std::string::npos &&
            transcript.find(new_heading) != std::string::npos,
        "the resumed transcript shows both legacy and new windows in local time");
  const auto diarize_run = job_dir / "diarize" / "speaker-fixture";
  fs::create_directories(diarize_run);
  Check(jobs::WriteFileAtomic(diarize_run / "turns.json", TurnsToJson({{0, 6, 0}})),
        "write speaker turns for alignment");
  const auto aligned = AlignJob(id, first.run_id, "speaker-fixture");
  const auto aligned_text = Slurp(aligned.aligned_path);
  Check(aligned.ok && aligned_text.find(old_heading) != std::string::npos &&
            aligned_text.find(new_heading) != std::string::npos,
        "alignment preserves the localized headings from the resumed run");
}

void TestSentencesSurviveResume() {
  const auto id = NewJob(kTotal, JobState::kComplete);
  MakeAudio(id, kTotal);
  FakeTranscriber tx;
  tx.tokens = {{" one.", 0.25, 0.5}};
  auto o = Opts(id);
  o.cancel = [&] { return tx.starts.size() >= 1; };
  const auto first = RunTranscribeStage(tx, o);
  const auto committed = SegmentsOf(id, first.run_id);
  Check(committed.size() == 1 && committed[0]["sentences"].size() == 1 &&
            committed[0]["sentences"][0]["start_frame"] == 4000 &&
            committed[0]["sentences"][0]["end_frame"] == 8000 &&
            committed[0]["sentences"][0]["text"] == "one.",
        "a window stores its timed sentences");
  o.cancel = nullptr;
  const auto second = RunTranscribeStage(tx, o);
  const auto segs = SegmentsOf(id, second.run_id);
  Check(second.state == JobState::kComplete && segs.size() == 6 && segs[0] == committed[0] &&
            segs[1]["sentences"][0]["start_frame"] == kWindow + 4000,
        "resume keeps committed sentences and offsets the new ones");
}

void TestCrashBetweenWriteAndCheckpoint() {
  // A window whose segment reached segments.json but whose checkpoint did not
  // must be redone exactly once (no duplicate).
  const auto id = NewJob(kTotal, JobState::kComplete);
  MakeAudio(id, kTotal);
  FakeTranscriber tx;
  auto o = Opts(id);
  o.cancel = [&] { return tx.starts.size() >= 2; };
  const auto first = RunTranscribeStage(tx, o);
  const fs::path seg = jobs::JobDir(id) / "transcribe" / first.run_id / "segments.json";
  auto doc = json::parse(Slurp(seg));
  json extra = doc["segments"].back();
  extra["start_frame"] = 2 * kWindow;
  extra["end_frame"] = 3 * kWindow;
  extra["text"] = "orphan";
  doc["segments"].push_back(extra);
  jobs::WriteFileAtomic(seg, doc.dump());
  o.cancel = nullptr;
  const auto second = RunTranscribeStage(tx, o);
  Check(second.state == JobState::kComplete, "crash recovery completes");
  const auto segs = SegmentsOf(id, second.run_id);
  Check(segs.size() == 6, "orphan replaced, no duplicates");
  bool orphan = false;
  for (const auto& s : segs) orphan = orphan || s["text"] == "orphan";
  Check(!orphan, "orphan segment dropped");
}

void TestNeverPastWatermark() {
  // Static watermark: audio beyond it holds a sentinel that must never be read.
  const auto id = NewJob(24000, JobState::kPaused);
  MakeAudio(id, kTotal, /*sentinel_from=*/24000);
  FakeTranscriber tx;
  const auto r = RunTranscribeStage(tx, Opts(id));
  Check(r.state == JobState::kPaused, "record paused with a partial window left pauses the stage");
  Check(r.frames_done == kWindow, "only the full window below the watermark was consumed");
  Check(!tx.saw_sentinel, "no frame past the watermark was read");

  // Watermark that advances while the stage runs (simulated concurrent recorder).
  const auto cid = NewJob(20000, JobState::kRunning);
  MakeAudio(cid, kTotal);
  FakeTranscriber live;
  std::atomic<long> violations{0};
  live.on_call = [&](long, long last) {
    const auto j = jobs::LoadJob(cid);
    if (!j || static_cast<std::uint64_t>(last) + 1 > j->committed_frames) ++violations;
  };
  std::vector<double> progress;
  auto o = Opts(cid);
  o.on_progress = [&](double p) { progress.push_back(p); };
  // A live recorder holds the record stage until it has written the final state.
  auto recording = jobs::StageLock::TryAcquire(cid, Stage::kRecord);
  std::thread recorder([&] {
    for (std::uint64_t mark : {std::uint64_t{40000}, std::uint64_t{64000}, kTotal}) {
      std::this_thread::sleep_for(std::chrono::milliseconds(30));
      jobs::UpdateJob(cid, [&](Job& j) {
        j.committed_frames = mark;
        if (mark == kTotal) j.record.state = JobState::kComplete;
        return true;
      });
    }
  });
  const auto lr = RunTranscribeStage(live, o);
  recorder.join();
  recording.reset();
  Check(lr.state == JobState::kComplete, "stage follows a growing record to completion: " + lr.error);
  Check(violations == 0, "never read past the watermark while it advanced");
  Check(live.starts.size() == 6, "all windows transcribed once");
  Check(std::is_sorted(progress.begin(), progress.end()), "T5 monotonic while recording");
  const auto below = std::count_if(progress.begin(), progress.end(), [](double p) { return p < 100.0; });
  Check(below > 0 && progress.back() == 100.0 && std::count(progress.begin(), progress.end(), 100.0) == 1,
        "T5 stays below 100 until the record is complete");
}

// Checks made at the same moment must not take each other for the recorder.
void TestConcurrentChecks() {
  const auto id = NewJob(20000, JobState::kRunning);
  std::atomic<int> alive{0};
  std::vector<std::thread> readers;
  for (int i = 0; i < 8; ++i) {
    readers.emplace_back([&] {
      for (int n = 0; n < 300; ++n) alive += jobs::RecordInterrupted(id) ? 0 : 1;
    });
  }
  for (auto& reader : readers) reader.join();
  Check(alive == 0, "every concurrent check sees the interruption: " + std::to_string(alive.load()) +
                        " did not");
}

// A recorder that dies leaves the job saying `running`; only its lock is released.
void TestInterruptedRecord() {
  const auto id = NewJob(20000, JobState::kRunning);
  MakeAudio(id, kTotal, /*sentinel_from=*/24000);
  auto recording = jobs::StageLock::TryAcquire(id, Stage::kRecord);
  Check(recording != nullptr && !jobs::RecordInterrupted(id), "a held record stage is alive");
  FakeTranscriber tx;
  std::thread recorder([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    jobs::UpdateJob(id, [](Job& j) {
      j.committed_frames = 24000;
      return true;
    });
    recording.reset();  // killed: no final state
  });
  const auto r = RunTranscribeStage(tx, Opts(id));
  recorder.join();
  Check(r.state == JobState::kComplete, "an interrupted recording ends the stage: " + r.error);
  Check(r.frames_done == 24000 && !tx.saw_sentinel, "exactly the committed audio is transcribed");
  const auto job = jobs::LoadJob(id);
  Check(job && job->record.state == JobState::kRunning && jobs::RecordInterrupted(id),
        "the record stage is left as interrupted");
}

void TestCorruptWav() {
  {
    const auto id = NewJob(kTotal, JobState::kComplete);
    MakeAudio(id, kTotal);
    std::fstream f(jobs::JobDir(id) / "audio.wav", std::ios::in | std::ios::out | std::ios::binary);
    f.write("XXXX", 4);
    f.close();
    FakeTranscriber tx;
    const auto r = RunTranscribeStage(tx, Opts(id));
    Check(r.state == JobState::kFailed && r.error.find("invalid header") != std::string::npos,
          "bad header fails with a clear error: " + r.error);
    Check(tx.starts.empty(), "no transcription on a corrupt WAV");
    const auto j = jobs::LoadJob(id);
    Check(j && j->transcribe.state == JobState::kFailed && !j->transcribe.error.empty(),
          "failed state and error persisted");
  }
  {
    const auto id = NewJob(kTotal, JobState::kComplete);
    MakeAudio(id, kTotal);
    fs::resize_file(jobs::JobDir(id) / "audio.wav", 44 + 4 * 1000);
    FakeTranscriber tx;
    const auto r = RunTranscribeStage(tx, Opts(id));
    Check(r.state == JobState::kFailed && r.error.find("truncated") != std::string::npos,
          "truncated WAV fails: " + r.error);
  }
  {
    const auto id = NewJob(kTotal + 16000, JobState::kRunning);  // watermark beyond the file
    MakeAudio(id, kTotal);
    FakeTranscriber tx;
    const auto r = RunTranscribeStage(tx, Opts(id));
    Check(r.state == JobState::kFailed && r.error.find("fewer than") != std::string::npos,
          "length vs watermark mismatch fails: " + r.error);
  }
  {
    const auto id = NewJob(kTotal, JobState::kComplete);  // no audio.wav at all
    FakeTranscriber tx;
    const auto r = RunTranscribeStage(tx, Opts(id));
    Check(r.state == JobState::kFailed, "missing WAV fails");
    FakeTranscriber retry;
    MakeAudio(id, kTotal);
    const auto again = RunTranscribeStage(retry, Opts(id));
    Check(again.state == JobState::kComplete, "an explicit re-run after repair works: " + again.error);
  }
}

void TestInferenceFailureKeepsCheckpoint() {
  const auto id = NewJob(kTotal, JobState::kComplete);
  MakeAudio(id, kTotal);
  FakeTranscriber failing;
  failing.backend = "CUDA0";
  failing.on_call = [](long first, long) {
    if (first > 0) throw std::runtime_error("backend rejected the window");
  };
  const auto failed = RunTranscribeStage(failing, Opts(id));
  Check(failed.state == JobState::kFailed &&
            failed.error.find("backend rejected the window") != std::string::npos,
        "inference failure is visible: " + failed.error);
  Check(failed.frames_done == kWindow && failed.backend == "CUDA0",
        "failed inference leaves the last completed window and backend intact");
  const auto job = jobs::LoadJob(id);
  Check(job && job->transcribe.state == JobState::kFailed &&
            job->transcribe.backend == "CUDA0" && job->transcribe.error == failed.error,
        "detached status can read the committed backend and error");
  Check(SegmentsOf(id, failed.run_id).size() == 1, "failed window did not write any segments");

  FakeTranscriber cpu;
  const auto resumed = RunTranscribeStage(cpu, Opts(id));
  Check(resumed.state == JobState::kComplete && resumed.run_id == failed.run_id &&
            resumed.backend == "CPU",
        "explicit retry completes the same run and reports the last backend");
  Check(!cpu.starts.empty() && cpu.starts.front() == kWindow,
        "retry transcribes the failed window without skipping frames");
  const auto completed = jobs::LoadJob(id);
  Check(completed && completed->transcribe.backend == "CPU",
        "job status reports the backend that completed the last window");
}

void TestLockAndRecordFailure() {
  const auto id = NewJob(kTotal, JobState::kComplete);
  MakeAudio(id, kTotal);
  auto lock = jobs::StageLock::TryAcquire(id, Stage::kTranscribe);
  FakeTranscriber tx;
  const auto locked = RunTranscribeStage(tx, Opts(id));
  Check(locked.state == JobState::kFailed && locked.error.find("locked") != std::string::npos,
        "second runner is refused by the stage lock");
  lock.reset();

  const auto fid = NewJob(20000, JobState::kFailed);
  MakeAudio(fid, kTotal);
  jobs::UpdateJob(fid, [](Job& j) {
    j.record.error = "disk full";
    return true;
  });
  FakeTranscriber tx2;
  const auto r = RunTranscribeStage(tx2, Opts(fid));
  Check(r.state == JobState::kFailed && r.error.find("record stage failed") != std::string::npos,
        "failed record fails the stage once the watermark audio is consumed: " + r.error);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const fs::path scratch = argv[1];
  std::error_code ec;
  fs::remove_all(scratch, ec);
  fs::create_directories(scratch);
  SetHome(scratch.string());
  TestSha();
  TestPercent();
  TestUninterruptedAndResume();
  TestSentencesSurviveResume();
  TestCrashBetweenWriteAndCheckpoint();
  TestNeverPastWatermark();
  TestInterruptedRecord();
  TestConcurrentChecks();
  TestCorruptWav();
  TestLockAndRecordFailure();
  TestInferenceFailureKeepsCheckpoint();
  TestResumeLegacyWallTimes();
  if (failures == 0) std::cout << "transcribe-stage: all checks passed\n";
  return failures == 0 ? 0 : 1;
}

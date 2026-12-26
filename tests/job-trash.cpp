// The trash at core level: locks, late workers, restore conflicts, links and the purge. Runs on
// every platform. Usage: job-trash-test <scratch directory>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>

#include "tinto/job_process.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_trash.hpp"
#include "tinto/job_update.hpp"
#include "tinto/timestamp.hpp"

#ifdef __linux__
#include <fcntl.h>

#include <cerrno>
#include <cstdio>

// Stands in for rename() so a test can make a move and its rollback fail: every source holding
// `fail_from` and every target ending in `fail_to` is refused while set.
static std::string fail_from, fail_to;
extern "C" int rename(const char* from, const char* to) noexcept {
  const std::string source = from, target = to;
  if ((!fail_from.empty() && source.find(fail_from) != std::string::npos) ||
      (!fail_to.empty() && target.size() >= fail_to.size() &&
       target.compare(target.size() - fail_to.size(), fail_to.size(), fail_to) == 0)) {
    errno = EACCES;
    return -1;
  }
  return renameat(AT_FDCWD, from, AT_FDCWD, to);
}
#endif

namespace fs = std::filesystem;
using tinto::Stage;
using tinto::jobs::MoveToTrash;
using tinto::jobs::PurgeTrash;
using tinto::jobs::RestoreFromTrash;
using tinto::jobs::TrashKind;

namespace {

int failures = 0;

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      std::cerr << "FAIL line " << __LINE__ << ": " << #condition << "\n";      \
      ++failures;                                                               \
    }                                                                           \
  } while (false)

void Write(const fs::path& file, const std::string& text) {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

std::string Read(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Every file of a job with its bytes; lock files are not job data.
std::map<std::string, std::string> Snapshot(const fs::path& dir) {
  std::map<std::string, std::string> files;
  for (const auto& entry : fs::recursive_directory_iterator(dir)) {
    if (!entry.is_regular_file() || entry.path().extension() == ".lock") continue;
    files[entry.path().lexically_relative(dir).generic_string()] = Read(entry.path());
  }
  return files;
}

std::string MakeJob() {
  tinto::Job job;
  job.transcription_model = "fake-model";
  if (!tinto::jobs::CreateJob(job)) std::exit(1);
  CHECK(tinto::jobs::UpdateJob(job.id, [](tinto::Job& j) {
    tinto::TransitionStage(j, Stage::kTranscribe, tinto::JobState::kRunning);
    j.transcribe.checkpoint = "cp";
    tinto::TransitionStage(j, Stage::kTranscribe, tinto::JobState::kComplete);
    return true;
  }));
  const auto dir = tinto::jobs::JobDir(job.id);
  Write(dir / "audio.wav", "RIFF audio");
  Write(dir / "timemap.json", "{}");
  for (const std::string run : {"a", "b"}) {
    Write(dir / "transcribe" / run / "transcript.md", "text " + run);
    Write(dir / "diarize" / run / "turns.json", "turns " + run);
    Write(dir / "diarize" / run / "meta.json", "meta " + run);
    Write(dir / "diarize" / run / "aligned.md", "aligned " + run);
    Write(dir / "diarize" / run / "aligned.json", "{}");
  }
  Write(dir / "transcribe" / "latest", "b\n");
  Write(dir / "diarize" / "latest", "b\n");
  return job.id;
}

// Rewrites the deletion instant of an entry.
void Backdate(const std::string& entry, std::int64_t utc_ms) {
  const auto file = tinto::jobs::TrashDir() / entry / "entry.json";
  auto text = Read(file);
  const auto key = text.find("\"deleted_at\"");
  const auto from = text.find('"', text.find(':', key)) + 1;
  text.replace(from, text.find('"', from) - from, tinto::time::FormatUtc(utc_ms));
  Write(file, text);
}

// A directory link that needs no privilege: a junction on Windows.
bool Link(const fs::path& target, const fs::path& link) {
#ifdef _WIN32
  const std::string command = "cmd /c mklink /J \"" + link.string() + "\" \"" +
                              target.string() + "\" > NUL";
  return std::system(command.c_str()) == 0;
#else
  std::error_code ec;
  fs::create_directory_symlink(target, link, ec);
  return !ec;
#endif
}

void WholeJob() {
  const auto id = MakeJob();
  const auto dir = tinto::jobs::JobDir(id);
  const auto before = Snapshot(dir);
  const auto done = MoveToTrash(id, TrashKind::kJob);
  CHECK(done.ok() && !done.entry.empty());
  CHECK(!fs::exists(dir));

  // Late workers and writers never bring the job back.
  for (const auto stage : tinto::kAllStages) CHECK(!tinto::jobs::StageLock::TryAcquire(id, stage));
  CHECK(!tinto::jobs::UpdateJob(id, [](tinto::Job&) { return true; }));
  CHECK(!fs::exists(dir));

  CHECK(MoveToTrash(id, TrashKind::kJob).error == "job " + id + " not found");
  const auto restored = RestoreFromTrash(id, std::nullopt);
  CHECK(restored.ok() && restored.kind == TrashKind::kJob);
  CHECK(Snapshot(dir) == before);
  CHECK(!fs::exists(tinto::jobs::TrashDir() / done.entry));
  CHECK(!RestoreFromTrash(id, std::nullopt).ok());

  // An existing job is never overwritten.
  CHECK(MoveToTrash(id, TrashKind::kJob).ok());
  Write(dir / "job.json", "other");
  CHECK(RestoreFromTrash(id, std::nullopt).error ==
        "job " + id + " already exists; nothing was restored");
  CHECK(Read(dir / "job.json") == "other");
  fs::remove_all(dir);
  CHECK(RestoreFromTrash(id, std::nullopt).ok());
  CHECK(Snapshot(dir) == before);
}

void Partial() {
  const auto id = MakeJob();
  const auto dir = tinto::jobs::JobDir(id);
  const auto before = Snapshot(dir);

  CHECK(MoveToTrash(id, TrashKind::kTranscript).ok());
  auto job = tinto::jobs::LoadJob(id);
  CHECK(job->transcribe.state == tinto::JobState::kPending && job->transcribe.checkpoint.empty());
  CHECK(job->transcription_model.empty());
  auto after = Snapshot(dir);
  for (const auto& file : before) {
    const bool gone = file.first.rfind("transcribe/", 0) == 0 ||
                      file.first.find("aligned.") != std::string::npos;
    CHECK(gone ? after.count(file.first) == 0
               : (file.first == "job.json" || after[file.first] == file.second));
  }
  CHECK(MoveToTrash(id, TrashKind::kTranscript).error ==
        "job " + id + " has no transcript to delete");

  // A newer transcript is not overwritten, and nothing moves.
  Write(dir / "transcribe" / "c" / "transcript.md", "newer");
  const auto newer = Snapshot(dir);
  CHECK(!RestoreFromTrash(id, TrashKind::kTranscript).ok());
  CHECK(Snapshot(dir) == newer);
  fs::remove_all(dir / "transcribe");
  fs::create_directory(dir / "transcribe");  // an empty directory is not data
  CHECK(RestoreFromTrash(id, TrashKind::kTranscript).ok());
  CHECK(Snapshot(dir) == before);

  CHECK(MoveToTrash(id, TrashKind::kAudio).ok());
  CHECK(!fs::exists(dir / "audio.wav"));
  CHECK(tinto::jobs::LoadJob(id)->audio_deleted);
  CHECK(MoveToTrash(id, TrashKind::kAudio).error == "the audio of job " + id +
                                                       " was already deleted");
  Write(dir / "audio.wav", "other");
  CHECK(!RestoreFromTrash(id, TrashKind::kAudio).ok());
  CHECK(Read(dir / "audio.wav") == "other");
  fs::remove(dir / "audio.wav");

  // Audio, then the job: the newest comes back first.
  CHECK(MoveToTrash(id, TrashKind::kJob).ok());
  CHECK(RestoreFromTrash(id, TrashKind::kAudio).error ==
        "job " + id + " is not there; restore the whole job first");
  CHECK(RestoreFromTrash(id, std::nullopt).kind == TrashKind::kJob);
  CHECK(RestoreFromTrash(id, std::nullopt).kind == TrashKind::kAudio);
  CHECK(Snapshot(dir) == before);

  // A failed stage with no files is only reset: no entry, so it cannot hide a real one.
  CHECK(MoveToTrash(id, TrashKind::kTranscript).ok());
  CHECK(tinto::jobs::UpdateJob(id, [](tinto::Job& j) {
    tinto::TransitionStage(j, Stage::kTranscribe, tinto::JobState::kRunning);
    return tinto::TransitionStage(j, Stage::kTranscribe, tinto::JobState::kFailed, "boom");
  }));
  const auto reset = MoveToTrash(id, TrashKind::kTranscript);
  CHECK(reset.ok() && reset.entry.empty());
  CHECK(RestoreFromTrash(id, std::nullopt).ok());
  CHECK(Snapshot(dir) == before);
}

void Busy() {
  const auto id = MakeJob();
  const auto before = Snapshot(tinto::jobs::JobDir(id));
  for (const auto stage : tinto::kAllStages) {
    const auto lock = tinto::jobs::StageLock::TryAcquire(id, stage);
    for (const auto kind : {TrashKind::kJob, TrashKind::kTranscript, TrashKind::kAudio}) {
      CHECK(MoveToTrash(id, kind).error.find("is locked by a worker") != std::string::npos);
    }
  }
#ifndef _WIN32
  // A published live worker (this process) refuses too. On Windows only a real worker counts.
  for (const auto stage : tinto::kAllStages) {
    const tinto::jobs::StagePidFile pid(id, stage);
    CHECK(MoveToTrash(id, TrashKind::kJob).error.find("is running (PID ") != std::string::npos);
  }
#endif
  CHECK(Snapshot(tinto::jobs::JobDir(id)) == before);
}

void Links(const fs::path& scratch) {
  const auto outside = scratch / "outside";
  Write(outside / "aligned.md", "keep");
  Write(outside / "audio.wav", "keep");
  Write(outside / "job.json", "keep");
  const auto kept = Snapshot(outside);

  const auto id = MakeJob();
  const auto dir = tinto::jobs::JobDir(id);
  CHECK(Link(outside, dir / "diarize" / "linked"));
  CHECK(Link(outside, dir / "linked"));
  CHECK(MoveToTrash(id, TrashKind::kTranscript).ok());
  CHECK(Snapshot(outside) == kept);
  const auto whole = MoveToTrash(id, TrashKind::kJob);
  CHECK(whole.ok());
  Backdate(whole.entry, tinto::time::NowMs() - tinto::jobs::kTrashRetentionMs - 60000);
  CHECK(PurgeTrash(tinto::time::NowMs()).empty());
  CHECK(!fs::exists(tinto::jobs::TrashDir() / whole.entry));
  CHECK(Snapshot(outside) == kept);

  // A job directory that is itself a link is refused.
  const std::string linked = "linked-job";
  CHECK(Link(outside, tinto::jobs::JobDir(linked)));
  CHECK(MoveToTrash(linked, TrashKind::kJob).error.find("is a link") != std::string::npos);
  CHECK(Snapshot(outside) == kept);
  fs::remove(tinto::jobs::JobDir(linked));
}

#ifdef __linux__
// A deletion whose rollback also fails keeps the entry: it holds the only copy.
void FailedRollback() {
  const auto id = MakeJob();
  const auto dir = tinto::jobs::JobDir(id);
  const auto before = Snapshot(dir);
  fail_from = "aligned.md";  // the second file cannot leave the job
  fail_to = id + "/transcribe";  // and the first cannot go back
  const auto failed = MoveToTrash(id, TrashKind::kTranscript);
  fail_from.clear();
  fail_to.clear();
  CHECK(!failed.ok());
  CHECK(!fs::exists(dir / "transcribe"));
  CHECK(RestoreFromTrash(id, TrashKind::kTranscript).ok());
  CHECK(Snapshot(dir) == before);
}
#endif

// Restoring one named entry, also an older one that the job and kind alone cannot reach.
void ChosenEntry() {
  const auto id = MakeJob();
  const auto dir = tinto::jobs::JobDir(id);
  const auto older = MoveToTrash(id, TrashKind::kTranscript).entry;
  Write(dir / "transcribe" / "c" / "transcript.md", "text c");
  const auto newer = MoveToTrash(id, TrashKind::kTranscript).entry;
  const auto other = MakeJob();
  CHECK(!RestoreFromTrash(other, std::nullopt, older).ok());  // an entry of another job
  CHECK(!RestoreFromTrash(id, TrashKind::kAudio, older).ok());  // of another kind
  CHECK(!RestoreFromTrash(id, std::nullopt, "../jobs").ok());
  CHECK(RestoreFromTrash(id, std::nullopt, "").error ==
        "trash entry  of job " + id + " is not in the trash");
  const auto restored = RestoreFromTrash(id, std::nullopt, older);
  CHECK(restored.ok() && restored.entry == older && restored.kind == TrashKind::kTranscript);
  CHECK(Read(dir / "transcribe" / "a" / "transcript.md") == "text a");
  CHECK(!fs::exists(dir / "transcribe" / "c"));
  CHECK(fs::exists(tinto::jobs::TrashDir() / newer));
  CHECK(!RestoreFromTrash(id, std::nullopt, older).ok());
}

// A trash directory the user linked elsewhere works for delete, restore and purge alike.
void LinkedTrash(const fs::path& scratch) {
  const auto elsewhere = scratch / "linked trash";
  fs::create_directories(elsewhere);
  fs::remove_all(tinto::jobs::TrashDir());
  CHECK(Link(elsewhere, tinto::jobs::TrashDir()));
  const auto id = MakeJob();
  const auto before = Snapshot(tinto::jobs::JobDir(id));
  CHECK(MoveToTrash(id, TrashKind::kJob).ok());
  CHECK(RestoreFromTrash(id, std::nullopt).ok());
  CHECK(Snapshot(tinto::jobs::JobDir(id)) == before);
  const auto entry = MoveToTrash(id, TrashKind::kJob).entry;
  Backdate(entry, tinto::time::NowMs() - tinto::jobs::kTrashRetentionMs - 60000);
  CHECK(PurgeTrash(tinto::time::NowMs()).empty());
  CHECK(!fs::exists(elsewhere / entry));
  CHECK(fs::is_directory(elsewhere));
}

void Purge() {
  const auto now = tinto::time::NowMs();
  const auto old_id = MakeJob();
  const auto new_id = MakeJob();
  const auto old_entry = MoveToTrash(old_id, TrashKind::kJob).entry;
  const auto new_entry = MoveToTrash(new_id, TrashKind::kJob).entry;
  Backdate(old_entry, now - tinto::jobs::kTrashRetentionMs - 60000);
  Backdate(new_entry, now - tinto::jobs::kTrashRetentionMs + 60000);
  Write(tinto::jobs::TrashDir() / ".purging-leftover" / "file", "x");
  Write(tinto::jobs::TrashDir() / "undated" / "file", "x");
  CHECK(PurgeTrash(now).empty());
  CHECK(!fs::exists(tinto::jobs::TrashDir() / old_entry));
  CHECK(!fs::exists(tinto::jobs::TrashDir() / ".purging-leftover"));
  CHECK(fs::exists(tinto::jobs::TrashDir() / new_entry));
  CHECK(fs::exists(tinto::jobs::TrashDir() / "undated" / "file"));
  CHECK(!RestoreFromTrash(old_id, std::nullopt).ok());
  CHECK(RestoreFromTrash(new_id, std::nullopt).ok());
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const fs::path scratch = fs::absolute(argv[1]);
  fs::remove_all(scratch);
  const auto home = scratch / "home with spaces";
  fs::create_directories(home);
#ifdef _WIN32
  _putenv_s("TINTO_HOME", home.string().c_str());
#else
  setenv("TINTO_HOME", home.c_str(), 1);
#endif
  CHECK(PurgeTrash(tinto::time::NowMs()).empty());
  CHECK(!fs::exists(tinto::jobs::TrashDir()));  // a purge creates nothing

  WholeJob();
  Partial();
  Busy();
  Links(scratch);
  ChosenEntry();
  Purge();
#ifdef __linux__
  FailedRollback();
#endif
  LinkedTrash(scratch);
  if (failures == 0) std::cout << "job trash ok\n";
  return failures == 0 ? 0 : 1;
}

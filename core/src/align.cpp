#include "tinto/align.hpp"

#include <fstream>
#include <iterator>

#include "json.hpp"
#include "tinto/diarization.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/job_store.hpp"

namespace tinto {

namespace fs = std::filesystem;

namespace {
bool ReadAll(const fs::path& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return !in.bad();
}
}  // namespace

AlignResult AlignJob(const std::string& job_id, const std::string& transcript_path,
                     const std::string& run_id) {
  AlignResult r;
  std::string run = run_id;
  if (run.empty()) {
    const auto latest = LatestDiarizeRun(job_id);
    if (!latest) {
      r.error = "job " + job_id + " has no completed diarize run";
      return r;
    }
    run = *latest;
  }
  r.run_id = run;
  const auto dir = DiarizeDir(job_id) / run;
  auto turns = LoadRunTurns(job_id, run);
  if (!turns) {
    r.error = "diarize run " + run + " has no readable turns.json";
    return r;
  }
  std::string transcript;
  if (!ReadAll(transcript_path, transcript)) {
    r.error = "cannot read transcript " + transcript_path;
    return r;
  }
  const auto sha = Sha256Hex(transcript);
  const auto aligned = dir / "aligned.md";
  const auto meta_path = dir / "aligned.json";
  r.aligned_path = aligned.string();

  auto labeled = LabelTranscript(transcript, *turns);
  r.speakers = labeled.speakers;
  r.labeled_segments = labeled.labeled_segments;

  std::string previous;
  if (ReadAll(meta_path, previous)) {
    const auto doc = nlohmann::json::parse(previous, nullptr, false);
    std::string existing;
    if (doc.is_object() && doc.value("transcript_sha256", "") == sha &&
        ReadAll(aligned, existing) && existing == labeled.markdown) {
      r.ok = true;
      r.changed = false;
      return r;
    }
  }
  const nlohmann::ordered_json meta = {{"version", 1},
                                       {"transcript_path", transcript_path},
                                       {"transcript_sha256", sha},
                                       {"speakers", labeled.speakers},
                                       {"labeled_segments", labeled.labeled_segments}};
  if (!jobs::WriteFileAtomic(aligned, labeled.markdown) ||
      !jobs::WriteFileAtomic(meta_path, meta.dump(2))) {
    r.error = "cannot write " + aligned.string();
    return r;
  }
  r.ok = true;
  r.changed = true;
  return r;
}

}  // namespace tinto

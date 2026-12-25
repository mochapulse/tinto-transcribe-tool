#include "tinto/align.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>

#include "file_lock.hpp"
#include "json.hpp"
#include "tinto/capture.hpp"
#include "tinto/diarization.hpp"
#include "tinto/diarize_stage.hpp"
#include "tinto/job_store.hpp"
#include "tinto/timestamp.hpp"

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

namespace {

std::string Clock(double seconds) {
  const auto total_ms = static_cast<long long>(std::llround(seconds * 1000.0));
  char buf[48];
  std::snprintf(buf, sizeof(buf), "%02lld:%02lld:%02lld.%03lld", total_ms / 3600000,
                (total_ms / 60000) % 60, (total_ms / 1000) % 60, total_ms % 1000);
  return buf;
}

using Renderer = std::function<LabeledTranscript(const std::vector<SpeakerTurn>&)>;

// A stretch of transcript with one time range: a whole window, or one sentence of it.
struct Piece {
  double start = 0;
  double end = 0;
  std::string time;  // rendered meeting time of `start`
  std::string text;
};

Piece PieceOf(const nlohmann::json& item) {
  Piece p;
  p.start = static_cast<double>(item.value("start_frame", 0ull)) / kCaptureSampleRate;
  p.end = static_cast<double>(item.value("end_frame", 0ull)) / kCaptureSampleRate;
  std::optional<double> session;
  std::optional<std::int64_t> wall;
  if (item.contains("session_sec") && item["session_sec"].is_number())
    session = item["session_sec"].get<double>();
  if (item.contains("utc_ms") && item["utc_ms"].is_number_integer())
    wall = item["utc_ms"].get<std::int64_t>();
  p.time = time::TranscriptTime(p.start, session, wall, item.value("local_time", std::string()));
  p.text = item.value("text", std::string());
  return p;
}

// Sentences are labelled one by one, and consecutive ones of a window that share a
// label form one block. A window without sentences (older runs) is one block.
LabeledTranscript LabelSegments(const std::vector<SpeakerTurn>& turns,
                                const nlohmann::json& segments) {
  const SpeakerLabels labels(turns);
  LabeledTranscript result;
  result.speakers = labels.speakers();
  result.markdown = "# Transcript\n";
  const auto write = [&](const Piece& p, const std::string& label) {
    if (!label.empty()) ++result.labeled_segments;
    result.markdown += "\n**[" + Clock(p.start) + " — " + Clock(p.end) + "] · " +
                       (label.empty() ? "Unknown speaker" : label) + "**\n\n" + p.time + "\n\n" +
                       p.text + "\n";
  };
  for (const auto& segment : segments) {
    const Piece window = PieceOf(segment);
    if (!(window.end > window.start)) continue;
    Piece block;
    std::string block_label;
    bool open = false;
    for (const auto& item : segment.value("sentences", nlohmann::json::array())) {
      Piece sentence = PieceOf(item);
      const auto label = labels.For(sentence.start, sentence.end);
      if (open && label == block_label) {
        block.end = std::max(block.end, sentence.end);
        block.text += " " + sentence.text;
        continue;
      }
      if (open) write(block, block_label);
      block = std::move(sentence);
      block_label = label;
      open = true;
    }
    if (open) {
      write(block, block_label);
    } else {
      write(window, labels.For(window.start, window.end));
    }
  }
  return result;
}

// Resolve the diarize run, load its turns and write what `render` makes of them
// to aligned.md. `source` names the transcript input recorded in aligned.json.
AlignResult Merge(const std::string& job_id, const std::string& diarize_run,
                  const Renderer& render, const nlohmann::ordered_json& source) {
  AlignResult r;
  std::string run = diarize_run;
  if (run.empty()) {
    const auto latest = LatestDiarizeRun(job_id);
    if (!latest) {
      r.error = "job " + job_id + " has no completed diarize run";
      return r;
    }
    run = *latest;
  }
  r.run_id = run;
  const auto turns = LoadRunTurns(job_id, run);
  if (!turns) {
    r.error = "diarize run " + run + " has no readable turns.json";
    return r;
  }
  const auto dir = DiarizeDir(job_id) / run;
  const auto aligned = dir / "aligned.md";
  const auto meta_path = dir / "aligned.json";
  r.aligned_path = aligned.string();

  const auto labeled = render(*turns);
  r.speakers = labeled.speakers;
  r.labeled_segments = labeled.labeled_segments;

  nlohmann::ordered_json meta = source;
  meta["version"] = 1;
  meta["speakers"] = labeled.speakers;
  meta["labeled_segments"] = labeled.labeled_segments;

  std::string previous_meta, previous_md;
  if (ReadAll(meta_path, previous_meta) && ReadAll(aligned, previous_md) &&
      previous_md == labeled.markdown &&
      nlohmann::ordered_json::parse(previous_meta, nullptr, false) == meta) {
    r.ok = true;
    return r;
  }
  if (!jobs::WriteFileAtomic(aligned, labeled.markdown) ||
      !jobs::WriteFileAtomic(meta_path, meta.dump(2))) {
    r.error = "cannot write " + aligned.string();
    return r;
  }
  r.ok = true;
  r.changed = true;
  return r;
}

}  // namespace

AlignResult AlignJob(const std::string& job_id, const std::string& transcribe_run_id,
                     const std::string& diarize_run_id) {
  // A deletion holds job.lock, so it cannot remove the transcript while it is being merged.
  const FileLock lock(jobs::JobDir(job_id) / "job.lock");
  AlignResult r;
  const auto base = jobs::JobDir(job_id) / "transcribe";
  std::string run = transcribe_run_id;
  if (run.empty()) {
    std::string text;
    if (!ReadAll(base / "latest", text)) {
      r.error = "job " + job_id + " has no transcribe run";
      return r;
    }
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    run = text;
  }
  std::string raw;
  if (run.empty() || !ReadAll(base / run / "segments.json", raw)) {
    r.error = "transcribe run '" + run + "' has no readable segments.json";
    return r;
  }
  const auto doc = nlohmann::json::parse(raw, nullptr, false);
  if (!doc.is_object() || !doc.contains("segments") || !doc["segments"].is_array()) {
    r.error = "transcribe run " + run + " has an invalid segments.json";
    return r;
  }
  r = Merge(job_id, diarize_run_id,
            [&](const std::vector<SpeakerTurn>& turns) { return LabelSegments(turns, doc["segments"]); },
            {{"transcribe_run", run}, {"segments_sha256", Sha256Hex(raw)}});
  return r;
}

AlignResult AlignFile(const std::string& job_id, const std::string& transcript_path,
                      const std::string& diarize_run_id) {
  const FileLock lock(jobs::JobDir(job_id) / "job.lock");
  std::string transcript;
  if (!ReadAll(transcript_path, transcript)) {
    AlignResult r;
    r.error = "cannot read transcript " + transcript_path;
    return r;
  }
  return Merge(job_id, diarize_run_id,
               [&](const std::vector<SpeakerTurn>& turns) {
                 return LabelTranscript(transcript, turns);
               },
               {{"transcript_path", transcript_path}, {"transcript_sha256", Sha256Hex(transcript)}});
}

}  // namespace tinto

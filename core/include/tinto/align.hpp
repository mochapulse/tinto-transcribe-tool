#pragma once

#include <cstddef>
#include <string>

// Alignment merges diarization turns into a transcript. It is a separate, cheap
// step (plan Q3): it never runs the diarizer, so it can repeat whenever the
// transcript changes. Transcript headings and turns share the audio.wav clock.
namespace tinto {

struct AlignResult {
  bool ok = false;
  bool changed = false;          // false when aligned.md was already up to date
  std::string error;
  std::string run_id;            // diarize run used
  std::string aligned_path;      // <job>/diarize/<run>/aligned.md
  std::size_t speakers = 0;
  std::size_t labeled_segments = 0;
};

// Label the Markdown transcript at `transcript_path` with the speaker turns of
// diarize run `run_id` (empty = the `latest` run) and write
// <job>/diarize/<run>/aligned.md atomically, plus aligned.json recording the
// transcript path and SHA-256. When both hashes match the previous alignment
// nothing is rewritten (changed == false).
AlignResult AlignJob(const std::string& job_id, const std::string& transcript_path,
                     const std::string& run_id = "");

}  // namespace tinto

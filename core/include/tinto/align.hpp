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

// Align a transcribe run of the job (`transcribe_run_id`, empty = the stage's
// `latest`) with a diarize run (empty = `latest`). The labelled Markdown is built
// from <job>/transcribe/<run>/segments.json (segment start/end frames on the
// audio.wav clock) and written to <job>/diarize/<run>/aligned.md atomically,
// next to aligned.json (transcribe run id, segments.json SHA-256). When nothing
// changed since the previous alignment nothing is rewritten (changed == false).
AlignResult AlignJob(const std::string& job_id, const std::string& transcribe_run_id = "",
                     const std::string& diarize_run_id = "");

// Same merge for a free-standing Markdown transcript whose headings look like
// `**[HH:MM:SS.mmm — HH:MM:SS.mmm]**` (see LabelTranscript).
AlignResult AlignFile(const std::string& job_id, const std::string& transcript_path,
                      const std::string& diarize_run_id = "");

}  // namespace tinto

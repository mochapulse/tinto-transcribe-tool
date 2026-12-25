#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace tinto {

struct SpeakerTurn {
  double start_sec;
  double end_sec;
  int cluster;
};

struct LabeledTranscript {
  std::string markdown;
  std::size_t speakers = 0;
  std::size_t labeled_segments = 0;
};

// Names the speakers heard in a time range. Clusters are anonymous and numbered
// in order of first appearance; invalid turns are ignored.
class SpeakerLabels {
 public:
  explicit SpeakerLabels(std::vector<SpeakerTurn> turns);
  std::size_t speakers() const { return numbers_.size(); }
  // "Speaker 1", "Speaker 1 + Speaker 2", or empty when no turn covers the range.
  std::string For(double begin_sec, double end_sec) const;

 private:
  std::vector<SpeakerTurn> turns_;
  std::map<int, std::size_t> numbers_;
};

// Match transcript headings to turns on the same clock. Cluster labels are
// anonymous, understood only within this transcript, and assigned in order.
LabeledTranscript LabelTranscript(const std::string& markdown,
                                  std::vector<SpeakerTurn> turns);

// Noise floor added to the audio the int8 segmentation model reads, as a share of
// its RMS. Without it that model misses most speech in some recordings.
inline constexpr float kSegmentationDither = 0.25f;
// Cosine distance up to which automatic counting merges two groups of turns.
inline constexpr float kSpeakerMergeDistance = 0.45f;

struct SegmentationChoice {
  std::filesystem::path file;
  float dither = 0;  // share of RMS to add as noise before this model reads the audio
};

// The float pyannote model in `models`, which reads the audio as it is; an install
// that only has the int8 one of older versions uses that, with noise.
SegmentationChoice ChooseSegmentation(const std::filesystem::path& models);

// `samples` plus deterministic noise of standard deviation `share` * RMS.
std::vector<float> Dither(std::vector<float> samples, float share);

// The embedding model cannot read more than 122 s at once, and its memory grows
// by about 10 MB per second of audio.
inline constexpr double kEmbeddingWindowSeconds = 30;
// Equal parts of [start, end), none longer than that, to embed a turn in.
std::vector<std::pair<double, double>> EmbeddingWindows(double start_sec, double end_sec);

// Automatic speaker count. `embeddings[i]` is the voice embedding of `turns[i]`
// (empty when the turn is too short to have one). Turns of 1.5 s or more are
// grouped by average linkage up to `merge_distance`; groups with little speech
// (under 1% of it, at least 5 s and at most 30 s) are not speakers, and every turn
// goes to the closest remaining one. Returns the turns with new cluster numbers,
// overlapping or touching turns of one speaker joined.
std::vector<SpeakerTurn> ReclusterSpeakers(std::vector<SpeakerTurn> turns,
                                           std::vector<std::vector<float>> embeddings,
                                           float merge_distance);

// The first pass needs memory that grows with the audio length times the number of
// groups it finds, so automatic counting reads a long recording in blocks.
inline constexpr std::size_t kAnalysisBlockSeconds = 20 * 60;
// Equal [from, to) sample ranges, none longer than a block, covering `samples`. One
// range for a known speaker count, which only the single pass can honour.
std::vector<std::pair<std::size_t, std::size_t>> AnalysisBlocks(std::size_t samples,
                                                                int speaker_count);

// Offline local inference on mono 16 kHz PCM. Pass zero for automatic counting.
std::vector<SpeakerTurn> AnalyzeSpeakers(const std::vector<float>& samples,
                                         const std::filesystem::path& models,
                                         int threads, int speaker_count);

}  // namespace tinto

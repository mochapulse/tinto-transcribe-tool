#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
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

// Offline local inference on mono 16 kHz PCM. Pass zero for automatic counting.
std::vector<SpeakerTurn> AnalyzeSpeakers(const std::vector<float>& samples,
                                         const std::filesystem::path& models,
                                         int threads, int speaker_count);

}  // namespace tinto

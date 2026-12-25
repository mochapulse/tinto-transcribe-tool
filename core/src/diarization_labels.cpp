#include "tinto/diarization.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <random>
#include <regex>
#include <sstream>

namespace tinto {
namespace {

double Seconds(const std::string& text) {
  const auto first = text.find(':');
  const auto second = first + 3;
  const int h = std::stoi(text.substr(0, first));
  const int m = std::stoi(text.substr(first + 1, 2));
  const int s = std::stoi(text.substr(second + 1, 2));
  const int ms = text.size() > second + 3 ? std::stoi(text.substr(second + 4)) : 0;
  return h * 3600.0 + m * 60 + s + ms / 1000.0;
}

}  // namespace

SpeakerLabels::SpeakerLabels(std::vector<SpeakerTurn> turns) : turns_(std::move(turns)) {
  turns_.erase(std::remove_if(turns_.begin(), turns_.end(), [](const SpeakerTurn& turn) {
    return !std::isfinite(turn.start_sec) || !std::isfinite(turn.end_sec) ||
           turn.start_sec < 0 || turn.end_sec <= turn.start_sec || turn.cluster < 0;
  }), turns_.end());
  std::stable_sort(turns_.begin(), turns_.end(), [](const auto& a, const auto& b) {
    return a.start_sec < b.start_sec;
  });
  for (const auto& turn : turns_) {
    numbers_.try_emplace(turn.cluster, numbers_.size() + 1);
  }
}

std::string SpeakerLabels::For(double begin, double end) const {
  std::map<std::size_t, double> coverage;
  if (begin == end) {
    // An instant covers no time: it takes the turns around it, or else one ending there.
    for (const bool ending : {false, true}) {
      for (const auto& turn : turns_) {
        if (turn.start_sec <= begin && (ending ? begin == turn.end_sec : begin < turn.end_sec)) {
          coverage[numbers_.at(turn.cluster)] = 1;
        }
      }
      if (!coverage.empty()) break;
    }
  }
  for (const auto& turn : turns_) {
    if (turn.start_sec >= end) break;
    const auto seconds = std::min(end, turn.end_sec) - std::max(begin, turn.start_sec);
    if (seconds > 0) coverage[numbers_.at(turn.cluster)] += seconds;
  }
  double primary = 0;
  for (const auto& item : coverage) primary = std::max(primary, item.second);
  const auto minimum = std::max(primary * 0.25, std::min(0.15, (end - begin) / 2));
  std::string label;
  for (const auto& item : coverage) {
    if (item.second < minimum) continue;
    if (!label.empty()) label += " + ";
    label += "Speaker " + std::to_string(item.first);
  }
  return label;
}

SegmentationChoice ChooseSegmentation(const std::filesystem::path& models) {
  const auto current = models / "segmentation.onnx";
  const auto older = models / "segmentation.int8.onnx";
  std::error_code error;
  if (!std::filesystem::is_regular_file(current, error) &&
      std::filesystem::is_regular_file(older, error)) {
    return {older, kSegmentationDither};
  }
  return {current, 0};
}

std::vector<float> Dither(std::vector<float> samples, float share) {
  double energy = 0;
  for (const float x : samples) energy += static_cast<double>(x) * x;
  if (samples.empty()) return samples;
  // Uniform noise of width w has standard deviation w / sqrt(12).
  const auto width = static_cast<float>(share * std::sqrt(12 * energy / samples.size()));
  std::mt19937 random(1);
  for (float& x : samples) {
    x += (static_cast<float>(random()) / static_cast<float>(std::mt19937::max()) - 0.5f) * width;
  }
  return samples;
}

namespace {

constexpr double kMinClusteredSeconds = 1.5;

float Dot(const std::vector<float>& a, const std::vector<float>& b) {
  float sum = 0;
  for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) sum += a[i] * b[i];
  return sum;
}

void Normalize(std::vector<float>& v) {
  const float norm = std::sqrt(Dot(v, v));
  if (norm > 0) {
    for (float& x : v) x /= norm;
  }
}

// Average-linkage clustering of unit vectors, weighted by duration, stopping at
// `limit`. The nearest-neighbour chain keeps it quadratic in the number of turns.
std::vector<std::vector<std::size_t>> Group(const std::vector<const std::vector<float>*>& points,
                                            std::vector<double> weight, float limit) {
  const std::size_t n = points.size();
  std::vector<float> distance(n * n, 0);
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t j = 0; j < i; ++j) {
      distance[i * n + j] = distance[j * n + i] = 1 - Dot(*points[i], *points[j]);
    }
  }
  std::vector<std::vector<std::size_t>> members(n), groups;
  std::vector<std::size_t> active, chain;
  for (std::size_t i = 0; i < n; ++i) {
    members[i] = {i};
    active.push_back(i);
  }
  const auto retire = [&](std::size_t i) { active.erase(std::find(active.begin(), active.end(), i)); };
  while (!active.empty()) {
    if (chain.empty()) chain.push_back(active.front());
    const std::size_t a = chain.back();
    // The previous link wins ties, so the chain cannot cycle.
    std::size_t best = chain.size() > 1 ? chain[chain.size() - 2] : n;
    float closest = best < n ? distance[a * n + best] : std::numeric_limits<float>::max();
    for (const auto b : active) {
      if (b != a && distance[a * n + b] < closest) {
        best = b;
        closest = distance[a * n + b];
      }
    }
    if (best == n) {  // the last one left
      groups.push_back(std::move(members[a]));
      retire(a);
      chain.pop_back();
    } else if (chain.size() > 1 && best == chain[chain.size() - 2]) {
      chain.resize(chain.size() - 2);
      if (closest > limit) {
        // Average linkage never brings a third group closer, so both are final.
        for (const auto i : {a, best}) {
          groups.push_back(std::move(members[i]));
          retire(i);
        }
        continue;
      }
      for (const auto other : active) {
        const auto merged = static_cast<float>(
            (distance[a * n + other] * weight[a] + distance[best * n + other] * weight[best]) /
            (weight[a] + weight[best]));
        distance[a * n + other] = distance[other * n + a] = merged;
      }
      weight[a] += weight[best];
      members[a].insert(members[a].end(), members[best].begin(), members[best].end());
      retire(best);
    } else {
      chain.push_back(best);
    }
  }
  return groups;
}

}  // namespace

std::vector<std::pair<std::size_t, std::size_t>> AnalysisBlocks(std::size_t samples,
                                                                int speaker_count) {
  constexpr std::size_t limit = kAnalysisBlockSeconds * 16000;
  const std::size_t count =
      speaker_count != 0 || samples <= limit ? 1 : (samples - 1) / limit + 1;
  std::vector<std::pair<std::size_t, std::size_t>> blocks;
  for (std::size_t i = 0; i < count; ++i) {
    blocks.emplace_back(samples * i / count, samples * (i + 1) / count);
  }
  return blocks;
}

std::vector<std::pair<double, double>> EmbeddingWindows(double start_sec, double end_sec) {
  std::vector<std::pair<double, double>> windows;
  const double length = end_sec - start_sec;
  if (!(length > 0)) return windows;
  const auto count = static_cast<std::size_t>(std::ceil(length / kEmbeddingWindowSeconds));
  for (std::size_t i = 0; i < count; ++i) {
    windows.emplace_back(start_sec + length * i / count, start_sec + length * (i + 1) / count);
  }
  return windows;
}

std::vector<SpeakerTurn> ReclusterSpeakers(std::vector<SpeakerTurn> turns,
                                           std::vector<std::vector<float>> embeddings,
                                           float merge_distance) {
  embeddings.resize(turns.size());
  for (auto& v : embeddings) Normalize(v);
  const auto seconds = [&](std::size_t i) { return turns[i].end_sec - turns[i].start_sec; };

  std::vector<std::size_t> used;
  for (std::size_t i = 0; i < turns.size(); ++i) {
    if (!embeddings[i].empty() && seconds(i) >= kMinClusteredSeconds) used.push_back(i);
  }
  if (used.empty()) {  // only short turns: group what there is
    for (std::size_t i = 0; i < turns.size(); ++i) {
      if (!embeddings[i].empty()) used.push_back(i);
    }
  }
  if (used.empty()) return turns;

  std::vector<const std::vector<float>*> points;
  std::vector<double> weight;
  double total = 0;
  for (const auto i : used) {
    points.push_back(&embeddings[i]);
    weight.push_back(seconds(i));
    total += seconds(i);
  }
  const auto groups = Group(points, weight, merge_distance);
  std::vector<double> size(groups.size(), 0);
  for (std::size_t g = 0; g < groups.size(); ++g) {
    for (const auto k : groups[g]) size[g] += weight[k];
  }
  const double needed = std::clamp(total * 0.01, 5.0, 30.0);
  const auto largest = std::max_element(size.begin(), size.end()) - size.begin();
  std::vector<std::vector<float>> speakers;
  for (std::size_t g = 0; g < groups.size(); ++g) {
    if (size[g] < needed && static_cast<std::ptrdiff_t>(g) != largest) continue;
    std::vector<float> centre(points[groups[g].front()]->size(), 0);
    for (const auto k : groups[g]) {
      for (std::size_t d = 0; d < centre.size() && d < points[k]->size(); ++d) {
        centre[d] += (*points[k])[d] * static_cast<float>(weight[k]);
      }
    }
    Normalize(centre);
    speakers.push_back(std::move(centre));
  }

  int previous = 0;  // a turn without an embedding follows the one before it
  for (std::size_t i = 0; i < turns.size(); ++i) {
    if (!embeddings[i].empty()) {
      float best = -std::numeric_limits<float>::max();
      for (std::size_t s = 0; s < speakers.size(); ++s) {
        const float similarity = Dot(embeddings[i], speakers[s]);
        if (similarity > best) {
          best = similarity;
          previous = static_cast<int>(s);
        }
      }
    }
    turns[i].cluster = previous;
  }

  std::stable_sort(turns.begin(), turns.end(), [](const auto& a, const auto& b) {
    return a.start_sec < b.start_sec;
  });
  std::vector<SpeakerTurn> joined;
  std::map<int, std::size_t> last;  // the latest turn of each speaker
  for (const auto& turn : turns) {
    const auto found = last.find(turn.cluster);
    if (found != last.end() && turn.start_sec <= joined[found->second].end_sec) {
      auto& end = joined[found->second].end_sec;
      end = std::max(end, turn.end_sec);
    } else {
      last[turn.cluster] = joined.size();
      joined.push_back(turn);
    }
  }
  return joined;
}

LabeledTranscript LabelTranscript(const std::string& markdown, std::vector<SpeakerTurn> turns) {
  const SpeakerLabels labels(std::move(turns));
  const std::regex heading(
      R"(^\*\*\[([0-9]{2,6}:[0-5][0-9]:[0-5][0-9](?:\.[0-9]{3})?) — )"
      R"(([0-9]{2,6}:[0-5][0-9]:[0-5][0-9](?:\.[0-9]{3})?)\]\*\*$)");
  std::istringstream input(markdown);
  std::ostringstream output;
  LabeledTranscript result;
  result.speakers = labels.speakers();

  for (std::string line; std::getline(input, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::smatch match;
    if (std::regex_match(line, match, heading)) {
      const auto label = labels.For(Seconds(match[1].str()), Seconds(match[2].str()));
      if (!label.empty()) ++result.labeled_segments;
      line.insert(line.size() - 2, " · " + (label.empty() ? "Unknown speaker" : label));
    }
    output << line << '\n';
  }
  result.markdown = output.str();
  return result;
}

}  // namespace tinto

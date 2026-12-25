#include "tinto/diarization.hpp"

#include <algorithm>
#include <cmath>
#include <map>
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

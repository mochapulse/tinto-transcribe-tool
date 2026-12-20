#include <sstream>

#include "bench/runner_diarize.hpp"

namespace tinto::bench {

bool ParseDiarizeCandidates(const std::string& text, std::vector<DiarizeCandidate>* out,
                            std::string* error) {
  out->clear();
  std::istringstream lines(text);
  std::string line;
  int number = 0;
  while (std::getline(lines, line)) {
    ++number;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> cols;
    std::size_t begin = 0;
    for (;;) {
      const std::size_t tab = line.find('\t', begin);
      cols.push_back(line.substr(begin, tab == std::string::npos ? tab : tab - begin));
      if (tab == std::string::npos) break;
      begin = tab + 1;
    }
    if (cols.size() != 5 || cols[0].empty()) {
      *error = "line " + std::to_string(number) + ": expected 5 tab-separated columns";
      return false;
    }
    if (cols[1] != "eligible" && cols[1] != "not-eligible") {
      *error = "line " + std::to_string(number) + ": eligibility must be eligible or not-eligible";
      return false;
    }
    out->push_back({cols[0], cols[1], cols[2], cols[3], cols[4]});
  }
  return true;
}

}  // namespace tinto::bench

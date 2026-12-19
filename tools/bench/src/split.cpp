#include "bench/split.hpp"

#include <algorithm>
#include <cmath>

namespace tinto::bench {

std::vector<Chunk> SplitAtPauses(const std::vector<float>& samples, int sample_rate, double max_sec) {
  std::vector<Chunk> chunks;
  const std::size_t total = samples.size();
  if (total == 0) return chunks;
  const std::size_t max_len = max_sec > 0 ? static_cast<std::size_t>(max_sec * sample_rate) : total;
  if (max_len == 0 || total <= max_len) {
    chunks.push_back({0, total});
    return chunks;
  }
  const std::size_t frame = std::max<std::size_t>(1, static_cast<std::size_t>(0.02 * sample_rate));  // 20 ms
  const std::size_t frames = total / frame;
  // Energy per frame, then a 200 ms (10 frame) running mean centred on each frame.
  std::vector<double> energy(frames, 0.0);
  for (std::size_t f = 0; f < frames; ++f) {
    double sum = 0;
    for (std::size_t i = f * frame; i < (f + 1) * frame; ++i) sum += static_cast<double>(samples[i]) * samples[i];
    energy[f] = sum / static_cast<double>(frame);
  }
  std::vector<double> prefix(frames + 1, 0.0);
  for (std::size_t f = 0; f < frames; ++f) prefix[f + 1] = prefix[f] + energy[f];
  auto smoothed = [&](std::size_t f) {
    const std::size_t lo = f >= 5 ? f - 5 : 0, hi = std::min(frames, f + 5);
    return (prefix[hi] - prefix[lo]) / static_cast<double>(hi - lo);
  };
  std::size_t pos = 0;
  while (total - pos > max_len) {
    const std::size_t search_from = pos + static_cast<std::size_t>(0.6 * static_cast<double>(max_len));
    const std::size_t search_to = pos + max_len;  // exclusive upper bound for the cut
    std::size_t best = search_from / frame;
    double best_e = smoothed(best);
    for (std::size_t f = search_from / frame; f < frames && f * frame < search_to; ++f) {
      const double e = smoothed(f);
      if (e < best_e) { best_e = e; best = f; }  // earliest minimum on ties: deterministic
    }
    std::size_t cut = std::min(best * frame + frame / 2, search_to);
    if (cut <= pos) cut = std::min(search_to, total);
    chunks.push_back({pos, cut});
    pos = cut;
  }
  chunks.push_back({pos, total});
  return chunks;
}

}  // namespace tinto::bench

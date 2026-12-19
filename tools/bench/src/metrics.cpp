#include "bench/metrics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>

namespace tinto::bench {
namespace {

constexpr double kGridSec = 0.01;

// Hungarian algorithm (minimization) on a square cost matrix; returns column per row.
std::vector<int> Assign(const std::vector<std::vector<long long>>& cost) {
  const int n = static_cast<int>(cost.size());
  const long long kInf = std::numeric_limits<long long>::max() / 4;
  std::vector<long long> u(n + 1, 0), v(n + 1, 0);
  std::vector<int> p(n + 1, 0), way(n + 1, 0);
  for (int i = 1; i <= n; ++i) {
    p[0] = i;
    int j0 = 0;
    std::vector<long long> minv(n + 1, kInf);
    std::vector<char> used(n + 1, false);
    do {
      used[j0] = true;
      const int i0 = p[j0];
      long long delta = kInf;
      int j1 = 0;
      for (int j = 1; j <= n; ++j) {
        if (used[j]) continue;
        const long long cur = cost[i0 - 1][j - 1] - u[i0] - v[j];
        if (cur < minv[j]) { minv[j] = cur; way[j] = j0; }
        if (minv[j] < delta) { delta = minv[j]; j1 = j; }
      }
      for (int j = 0; j <= n; ++j) {
        if (used[j]) { u[p[j]] += delta; v[j] -= delta; }
        else minv[j] -= delta;
      }
      j0 = j1;
    } while (p[j0] != 0);
    do {
      const int j1 = way[j0];
      p[j0] = p[j1];
      j0 = j1;
    } while (j0);
  }
  std::vector<int> result(n, -1);
  for (int j = 1; j <= n; ++j) result[p[j] - 1] = j - 1;
  return result;
}

std::int64_t ToFrame(double sec) { return static_cast<std::int64_t>(std::llround(sec / kGridSec)); }

}  // namespace

double Rtf(double wall_sec, double audio_sec) {
  return audio_sec > 0 ? wall_sec / audio_sec : 0.0;
}

DerResult Der(const std::vector<SpeakerTurn>& reference, const std::vector<SpeakerTurn>& hypothesis,
              double collar_sec) {
  std::map<std::string, int> ref_ids, hyp_ids;
  for (const auto& t : reference) ref_ids.emplace(t.speaker, static_cast<int>(ref_ids.size()));
  for (const auto& t : hypothesis) hyp_ids.emplace(t.speaker, static_cast<int>(hyp_ids.size()));
  const int nr = static_cast<int>(ref_ids.size());
  const int nh = static_cast<int>(hyp_ids.size());

  DerResult result;
  result.reference_speakers = nr;
  result.hypothesis_speakers = nh;
  result.speaker_count_error = std::abs(nh - nr);

  std::int64_t last = 0;
  for (const auto& t : reference) last = std::max(last, ToFrame(t.end));
  for (const auto& t : hypothesis) last = std::max(last, ToFrame(t.end));
  if (last <= 0) return result;

  // Per-frame active speaker bitsets, built with difference arrays per speaker.
  const std::size_t frames = static_cast<std::size_t>(last);
  auto paint = [&](const std::vector<SpeakerTurn>& turns, const std::map<std::string, int>& ids,
                   int count) {
    std::vector<std::vector<int>> active(frames, std::vector<int>());
    std::vector<std::vector<int>> diff(static_cast<std::size_t>(count),
                                       std::vector<int>(frames + 1, 0));
    for (const auto& t : turns) {
      const std::int64_t a = std::max<std::int64_t>(0, ToFrame(t.start));
      const std::int64_t b = std::min<std::int64_t>(last, ToFrame(t.end));
      if (b <= a) continue;
      const int id = ids.at(t.speaker);
      ++diff[static_cast<std::size_t>(id)][static_cast<std::size_t>(a)];
      --diff[static_cast<std::size_t>(id)][static_cast<std::size_t>(b)];
    }
    for (int s = 0; s < count; ++s) {
      int run = 0;
      for (std::size_t f = 0; f < frames; ++f) {
        run += diff[static_cast<std::size_t>(s)][f];
        if (run > 0) active[f].push_back(s);
      }
    }
    return active;
  };
  const auto ref_active = paint(reference, ref_ids, nr);
  const auto hyp_active = paint(hypothesis, hyp_ids, nh);

  // Scored frames: outside the collar around every reference boundary.
  std::vector<char> scored(frames, 1);
  const std::int64_t collar = ToFrame(collar_sec);
  if (collar > 0) {
    for (const auto& t : reference) {
      for (const std::int64_t edge : {ToFrame(t.start), ToFrame(t.end)}) {
        for (std::int64_t f = std::max<std::int64_t>(0, edge - collar);
             f < std::min<std::int64_t>(last, edge + collar); ++f) {
          scored[static_cast<std::size_t>(f)] = 0;
        }
      }
    }
  }

  // Co-occurrence of (reference, hypothesis) speakers -> optimal one-to-one mapping.
  const int dim = std::max(nr, nh);
  std::vector<std::vector<long long>> overlap(dim, std::vector<long long>(dim, 0));
  for (std::size_t f = 0; f < frames; ++f) {
    if (!scored[f]) continue;
    for (int r : ref_active[f]) for (int h : hyp_active[f]) ++overlap[r][h];
  }
  std::vector<std::vector<long long>> cost(dim, std::vector<long long>(dim, 0));
  for (int r = 0; r < dim; ++r) for (int h = 0; h < dim; ++h) cost[r][h] = -overlap[r][h];
  const std::vector<int> map_ref_to_hyp = dim > 0 ? Assign(cost) : std::vector<int>();

  long long miss = 0, fa = 0, conf = 0, total = 0;
  for (std::size_t f = 0; f < frames; ++f) {
    if (!scored[f]) continue;
    const int n_ref = static_cast<int>(ref_active[f].size());
    const int n_hyp = static_cast<int>(hyp_active[f].size());
    int correct = 0;
    for (int r : ref_active[f]) {
      const int h = map_ref_to_hyp[static_cast<std::size_t>(r)];
      if (std::find(hyp_active[f].begin(), hyp_active[f].end(), h) != hyp_active[f].end()) ++correct;
    }
    total += n_ref;
    miss += std::max(0, n_ref - n_hyp);
    fa += std::max(0, n_hyp - n_ref);
    conf += std::min(n_ref, n_hyp) - correct;
  }
  result.reference_sec = static_cast<double>(total) * kGridSec;
  result.miss = static_cast<double>(miss) * kGridSec;
  result.false_alarm = static_cast<double>(fa) * kGridSec;
  result.confusion = static_cast<double>(conf) * kGridSec;
  result.der = total > 0 ? static_cast<double>(miss + fa + conf) / static_cast<double>(total) : 0.0;
  return result;
}

bool ParseTurns(const std::string& text, std::vector<SpeakerTurn>* turns, std::string* error) {
  std::istringstream lines(text);
  std::string line;
  int number = 0;
  while (std::getline(lines, line)) {
    ++number;
    const auto hash = line.find('#');
    if (hash != std::string::npos) line.erase(hash);
    std::istringstream fields(line);
    SpeakerTurn turn;
    if (!(fields >> turn.start)) {
      if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
      if (error) *error = "line " + std::to_string(number) + ": expected 'start end speaker'";
      return false;
    }
    if (!(fields >> turn.end >> turn.speaker) || turn.end < turn.start) {
      if (error) *error = "line " + std::to_string(number) + ": expected 'start end speaker'";
      return false;
    }
    turns->push_back(turn);
  }
  return true;
}

double WavDurationSec(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return -1.0;
  char riff[12];
  if (!in.read(riff, 12) || std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0) {
    return -1.0;
  }
  std::uint32_t byte_rate = 0;
  while (true) {
    char id[4];
    unsigned char size_bytes[4];
    if (!in.read(id, 4) || !in.read(reinterpret_cast<char*>(size_bytes), 4)) return -1.0;
    const std::uint32_t size = size_bytes[0] | (size_bytes[1] << 8) | (size_bytes[2] << 16) |
                               (static_cast<std::uint32_t>(size_bytes[3]) << 24);
    if (std::memcmp(id, "fmt ", 4) == 0) {
      unsigned char fmt[16];
      if (size < 16 || !in.read(reinterpret_cast<char*>(fmt), 16)) return -1.0;
      byte_rate = fmt[8] | (fmt[9] << 8) | (fmt[10] << 16) | (static_cast<std::uint32_t>(fmt[11]) << 24);
      in.seekg(static_cast<std::streamoff>(size - 16) + (size & 1), std::ios::cur);
    } else if (std::memcmp(id, "data", 4) == 0) {
      if (byte_rate == 0) return -1.0;
      // Streaming writers may leave the size at 0 or 0xFFFFFFFF: use the real file length.
      std::uint64_t bytes = size;
      const auto here = in.tellg();
      in.seekg(0, std::ios::end);
      const std::uint64_t remaining = static_cast<std::uint64_t>(in.tellg() - here);
      if (size == 0 || size == 0xFFFFFFFFu || bytes > remaining) bytes = remaining;
      return static_cast<double>(bytes) / static_cast<double>(byte_rate);
    } else {
      in.seekg(static_cast<std::streamoff>(size) + (size & 1), std::ios::cur);
    }
    if (!in) return -1.0;
  }
}

bool ReadFile(const std::string& path, std::string* contents) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream buffer;
  buffer << in.rdbuf();
  *contents = buffer.str();
  return true;
}

}  // namespace tinto::bench

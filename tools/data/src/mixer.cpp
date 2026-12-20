#include "mixer.hpp"

#include <algorithm>
#include <cmath>

namespace tinto_data {

namespace {

uint64_t splitmix64(uint64_t& s) {
  uint64_t z = (s += 0x9E3779B97F4A7C15ull);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

double mean_power(const std::vector<int16_t>& v) {
  if (v.empty()) return 0.0;
  long double acc = 0;
  for (int16_t s : v) acc += static_cast<long double>(s) * s;
  return static_cast<double>(acc / v.size());
}

}  // namespace

std::vector<int16_t> mix_at_snr(const std::vector<int16_t>& clean,
                                const std::vector<int16_t>& noise, double snr_db,
                                uint64_t seed) {
  if (clean.empty() || noise.empty()) return {};
  const double ps = mean_power(clean);
  if (ps <= 0.0) return {};

  uint64_t state = seed;
  const size_t start = static_cast<size_t>(splitmix64(state) % noise.size());

  // Power of the noise as it will actually be used (the looped window).
  long double acc = 0;
  for (size_t i = 0; i < clean.size(); ++i) {
    double v = noise[(start + i) % noise.size()];
    acc += static_cast<long double>(v) * v;
  }
  const double pn = static_cast<double>(acc / clean.size());
  if (pn <= 0.0) return {};

  const double gain = std::sqrt(ps / (pn * std::pow(10.0, snr_db / 10.0)));
  std::vector<int16_t> out(clean.size());
  for (size_t i = 0; i < clean.size(); ++i) {
    double v = clean[i] + gain * noise[(start + i) % noise.size()];
    v = std::nearbyint(v);
    out[i] = static_cast<int16_t>(std::clamp(v, -32768.0, 32767.0));
  }
  return out;
}

double measured_snr_db(const std::vector<int16_t>& clean, const std::vector<int16_t>& mixed) {
  const size_t n = std::min(clean.size(), mixed.size());
  long double ps = 0, pn = 0;
  for (size_t i = 0; i < n; ++i) {
    ps += static_cast<long double>(clean[i]) * clean[i];
    long double d = static_cast<long double>(mixed[i]) - clean[i];
    pn += d * d;
  }
  if (pn <= 0) return INFINITY;
  return static_cast<double>(10.0L * std::log10(ps / pn));
}

}  // namespace tinto_data

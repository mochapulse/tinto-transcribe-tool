// Test helper: writes a synthetic 16 kHz mono WAV from a list of segments, so tests never
// need real audio. Usage: make-test-wav <out.wav> <speech|silence>:<seconds> ...
// "speech" is a voiced, syllable-modulated harmonic signal (formant-shaped, with a gliding
// pitch) meant to pass a speech gate; "silence" is digital zero.
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "tinto/storage.hpp"

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kRate = 16000;

double Formant(double hz) {
  double gain = 0.0;
  for (const double center : {600.0, 1500.0, 2600.0}) {
    const double d = (hz - center) / 350.0;
    gain += std::exp(-d * d);
  }
  return gain;
}

void AppendSpeech(std::vector<float>& out, double seconds, std::uint32_t& rng) {
  const auto frames = static_cast<std::size_t>(seconds * kRate);
  double phase = 0.0;
  for (std::size_t i = 0; i < frames; ++i) {
    const double t = static_cast<double>(i) / kRate;
    const double f0 = 120.0 + 25.0 * std::sin(2.0 * kPi * 0.7 * t);
    phase += 2.0 * kPi * f0 / kRate;
    double sample = 0.0;
    for (int h = 1; h * f0 < 3800.0; ++h) sample += Formant(h * f0) * std::sin(h * phase) / h;
    const double syllable = 0.55 + 0.45 * std::sin(2.0 * kPi * 4.0 * t);
    rng = rng * 1664525u + 1013904223u;
    const double noise = (static_cast<double>(rng >> 8) / 16777216.0 - 0.5) * 0.02;
    out.push_back(static_cast<float>(0.35 * syllable * sample + noise));
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: make-test-wav <out.wav> <speech|silence>:<seconds> ...\n";
    return 2;
  }
  std::vector<float> samples;
  std::uint32_t rng = 12345;
  for (int i = 2; i < argc; ++i) {
    const std::string arg = argv[i];
    const auto colon = arg.find(':');
    const double seconds = colon == std::string::npos ? 0.0 : std::atof(arg.c_str() + colon + 1);
    if (seconds <= 0.0) {
      std::cerr << "bad segment: " << arg << "\n";
      return 2;
    }
    const std::string kind = arg.substr(0, colon);
    if (kind == "speech") {
      AppendSpeech(samples, seconds, rng);
    } else if (kind == "silence") {
      samples.insert(samples.end(), static_cast<std::size_t>(seconds * kRate), 0.0f);
    } else {
      std::cerr << "bad segment kind: " << kind << "\n";
      return 2;
    }
  }
  tinto::WavWriter wav;
  if (!wav.Open(argv[1], kRate, 1)) return 1;
  wav.Write(samples.data(), samples.size());
  wav.Commit();
  wav.Close();
  return 0;
}

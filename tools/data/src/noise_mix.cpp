// noise_mix: overlay a noise recording on a clean reference at a fixed SNR.
//
//   noise_mix --clean ref.wav --noise noise.wav --snr 10 --seed 42 --out mixed.wav
//
// Both inputs must be PCM16 WAV at the same sample rate (channel 0 is used).
// Same inputs and seed always produce a byte-identical output file.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "mixer.hpp"
#include "wav.hpp"

using namespace tinto_data;

static void usage() {
  std::fputs(
      "usage: noise_mix --clean FILE.wav --noise FILE.wav --snr DB --seed N --out FILE.wav\n"
      "  Overlays the noise on the clean reference at the requested SNR (dB).\n"
      "  Inputs: PCM16 WAV, same sample rate. Deterministic for a given seed.\n",
      stderr);
}

int main(int argc, char** argv) {
  std::string clean_path, noise_path, out_path;
  double snr = 0;
  bool have_snr = false, have_seed = false;
  unsigned long long seed = 0;
  for (int i = 1; i < argc; ++i) {
    auto next = [&](const char* name) -> const char* {
      if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", name); std::exit(2); }
      return argv[++i];
    };
    if (!std::strcmp(argv[i], "--clean")) clean_path = next("--clean");
    else if (!std::strcmp(argv[i], "--noise")) noise_path = next("--noise");
    else if (!std::strcmp(argv[i], "--out")) out_path = next("--out");
    else if (!std::strcmp(argv[i], "--snr")) { snr = std::atof(next("--snr")); have_snr = true; }
    else if (!std::strcmp(argv[i], "--seed")) { seed = std::strtoull(next("--seed"), nullptr, 10); have_seed = true; }
    else if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h")) { usage(); return 0; }
    else { std::fprintf(stderr, "unknown argument: %s\n", argv[i]); usage(); return 2; }
  }
  if (clean_path.empty() || noise_path.empty() || out_path.empty() || !have_snr || !have_seed) {
    usage();
    return 2;
  }
  Wav clean, noise;
  std::string err;
  if (!read_wav(clean_path, clean, err) || !read_wav(noise_path, noise, err)) {
    std::fprintf(stderr, "noise_mix: %s\n", err.c_str());
    return 1;
  }
  if (clean.sample_rate != noise.sample_rate) {
    std::fprintf(stderr, "noise_mix: sample rate mismatch (%u vs %u); resample first\n",
                 clean.sample_rate, noise.sample_rate);
    return 1;
  }
  Wav out;
  out.sample_rate = clean.sample_rate;
  out.samples = mix_at_snr(clean.samples, noise.samples, snr, seed);
  if (out.samples.empty()) {
    std::fputs("noise_mix: empty or silent input\n", stderr);
    return 1;
  }
  if (!write_wav(out_path, out, err)) {
    std::fprintf(stderr, "noise_mix: %s\n", err.c_str());
    return 1;
  }
  return 0;
}

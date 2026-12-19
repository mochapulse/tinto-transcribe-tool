// Tests for the noise mixer: SNR accuracy and byte-identical determinism.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../src/mixer.hpp"
#include "../src/wav.hpp"

using namespace tinto_data;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond, msg)                                              \
  do {                                                                \
    if (!(cond)) { std::fprintf(stderr, "FAIL: %s\n", msg); ++failures; } \
  } while (0)

static std::vector<int16_t> make_clean(size_t n) {
  std::vector<int16_t> v(n);
  for (size_t i = 0; i < n; ++i) {
    double t = double(i) / 16000.0;
    v[i] = static_cast<int16_t>(5000 * std::sin(2 * M_PI * 220 * t) + 3000 * std::sin(2 * M_PI * 1330 * t));
  }
  return v;
}

static std::vector<int16_t> make_noise(size_t n) {  // fixed LCG, shorter than the clean fixture
  std::vector<int16_t> v(n);
  uint32_t s = 12345;
  for (size_t i = 0; i < n; ++i) {
    s = s * 1664525u + 1013904223u;
    v[i] = static_cast<int16_t>(int((s >> 16) & 0x3FFF) - 8192);
  }
  return v;
}

static std::string slurp(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}

int main(int argc, char** argv) {
  const auto clean = make_clean(16000 * 5);
  const auto noise = make_noise(16000 * 3);

  for (double snr : {20.0, 10.0, 5.0, 0.0}) {
    auto mixed = mix_at_snr(clean, noise, snr, 42);
    CHECK(mixed.size() == clean.size(), "output length equals clean length");
    double got = measured_snr_db(clean, mixed);
    std::printf("requested %.1f dB, measured %.3f dB\n", snr, got);
    CHECK(std::fabs(got - snr) <= 0.5, "SNR within 0.5 dB");
  }

  // Determinism and seed sensitivity.
  CHECK(mix_at_snr(clean, noise, 10, 7) == mix_at_snr(clean, noise, 10, 7), "same seed, same samples");
  CHECK(mix_at_snr(clean, noise, 10, 7) != mix_at_snr(clean, noise, 10, 8), "different seed, different output");
  CHECK(mix_at_snr({}, noise, 10, 1).empty(), "empty clean gives empty output");
  CHECK(mix_at_snr(std::vector<int16_t>(100, 0), noise, 10, 1).empty(), "silent clean gives empty output");

  // End to end through the CLI: byte-identical files for the same seed.
  if (argc > 1) {
    fs::path dir = fs::temp_directory_path() / ("tinto_mixer_test_" + std::to_string(std::rand()));
    fs::create_directories(dir);
    std::string err;
    Wav c, n;
    c.samples = clean;
    n.samples = noise;
    CHECK(write_wav((dir / "c.wav").string(), c, err), "write clean");
    CHECK(write_wav((dir / "n.wav").string(), n, err), "write noise");
    auto run = [&](const char* out, int seed) {
      std::string cmd = std::string("\"") + argv[1] + "\" --clean \"" + (dir / "c.wav").string() +
                        "\" --noise \"" + (dir / "n.wav").string() + "\" --snr 5 --seed " +
                        std::to_string(seed) + " --out \"" + (dir / out).string() + "\"";
#ifdef _WIN32
      return std::system(("\"" + cmd + "\"").c_str());  // cmd.exe /c strips the outer quotes otherwise
#else
      return std::system(cmd.c_str());
#endif
    };
    CHECK(run("a.wav", 99) == 0, "CLI run a");
    CHECK(run("b.wav", 99) == 0, "CLI run b");
    CHECK(run("c2.wav", 100) == 0, "CLI run seed 100");
    CHECK(slurp(dir / "a.wav") == slurp(dir / "b.wav"), "CLI output byte-identical for the same seed");
    CHECK(slurp(dir / "a.wav") != slurp(dir / "c2.wav"), "CLI output differs for another seed");
    Wav back;
    CHECK(read_wav((dir / "a.wav").string(), back, err), "read back CLI output");
    CHECK(std::fabs(measured_snr_db(clean, back.samples) - 5.0) <= 0.5, "CLI output SNR within 0.5 dB");
    fs::remove_all(dir);
  }
  if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
  std::puts("test_mixer: all checks passed");
  return 0;
}

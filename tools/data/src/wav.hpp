// Minimal mono 16-bit PCM WAV reader/writer for the benchmark data tools.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace tinto_data {

struct Wav {
  uint32_t sample_rate = 16000;
  std::vector<int16_t> samples;  // mono
};

// Reads a PCM16 WAV file. Multi-channel input keeps channel 0 only.
// Returns false and sets `err` on failure.
bool read_wav(const std::string& path, Wav& out, std::string& err);

// Writes a canonical 44-byte-header mono PCM16 WAV file.
bool write_wav(const std::string& path, const Wav& wav, std::string& err);

}  // namespace tinto_data

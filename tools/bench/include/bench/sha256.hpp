#pragma once
// Minimal SHA-256 used to fingerprint audio, references and model files (D12).

#include <cstdint>
#include <string>

namespace tinto::bench {

class Sha256 {
 public:
  Sha256();
  void Update(const void* data, std::size_t size);
  // Finishes the digest and returns 64 lowercase hex characters.
  std::string FinalHex();

 private:
  void Block(const std::uint8_t* chunk);
  std::uint32_t state_[8];
  std::uint8_t buffer_[64];
  std::size_t buffered_ = 0;
  std::uint64_t total_ = 0;
};

std::string Sha256Hex(const std::string& data);
// Hex digest of a file's bytes; empty string when the file cannot be read.
std::string Sha256FileHex(const std::string& path);

}  // namespace tinto::bench

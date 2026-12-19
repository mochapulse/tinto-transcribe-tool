#include "wav.hpp"

#include <cstdio>
#include <cstring>

namespace tinto_data {

namespace {

uint32_t le32(const unsigned char* p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
uint16_t le16(const unsigned char* p) { return uint16_t(p[0] | p[1] << 8); }

void put32(std::vector<unsigned char>& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<unsigned char>(v >> (8 * i)));
}
void put16(std::vector<unsigned char>& b, uint16_t v) {
  b.push_back(static_cast<unsigned char>(v));
  b.push_back(static_cast<unsigned char>(v >> 8));
}

}  // namespace

bool read_wav(const std::string& path, Wav& out, std::string& err) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) { err = "cannot open " + path; return false; }
  std::vector<unsigned char> buf;
  unsigned char chunk[65536];
  size_t n;
  while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0) buf.insert(buf.end(), chunk, chunk + n);
  std::fclose(f);

  if (buf.size() < 12 || std::memcmp(buf.data(), "RIFF", 4) != 0 ||
      std::memcmp(buf.data() + 8, "WAVE", 4) != 0) {
    err = path + ": not a RIFF/WAVE file";
    return false;
  }
  uint16_t channels = 0, bits = 0, format = 0;
  uint32_t rate = 0;
  bool have_fmt = false;
  size_t pos = 12;
  while (pos + 8 <= buf.size()) {
    uint32_t sz = le32(&buf[pos + 4]);
    const unsigned char* body = &buf[pos + 8];
    size_t avail = buf.size() - (pos + 8);
    if (std::memcmp(&buf[pos], "fmt ", 4) == 0 && sz >= 16 && avail >= 16) {
      format = le16(body);
      channels = le16(body + 2);
      rate = le32(body + 4);
      bits = le16(body + 14);
      have_fmt = true;
    } else if (std::memcmp(&buf[pos], "data", 4) == 0) {
      if (!have_fmt || format != 1 || bits != 16 || channels < 1) {
        err = path + ": only PCM16 WAV is supported";
        return false;
      }
      size_t bytes = sz < avail ? sz : avail;  // tolerate truncated/streamed headers
      size_t frames = bytes / (2u * channels);
      out.sample_rate = rate;
      out.samples.resize(frames);
      for (size_t i = 0; i < frames; ++i)
        out.samples[i] = static_cast<int16_t>(le16(body + i * 2u * channels));
      return true;
    }
    pos += 8 + size_t(sz) + (sz & 1u);
  }
  err = path + ": no data chunk";
  return false;
}

bool write_wav(const std::string& path, const Wav& wav, std::string& err) {
  std::vector<unsigned char> b;
  uint32_t data_bytes = static_cast<uint32_t>(wav.samples.size() * 2);
  b.insert(b.end(), {'R', 'I', 'F', 'F'});
  put32(b, 36 + data_bytes);
  b.insert(b.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
  put32(b, 16);
  put16(b, 1);
  put16(b, 1);
  put32(b, wav.sample_rate);
  put32(b, wav.sample_rate * 2);
  put16(b, 2);
  put16(b, 16);
  b.insert(b.end(), {'d', 'a', 't', 'a'});
  put32(b, data_bytes);
  for (int16_t s : wav.samples) put16(b, static_cast<uint16_t>(s));
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) { err = "cannot write " + path; return false; }
  bool ok = std::fwrite(b.data(), 1, b.size(), f) == b.size();
  ok = (std::fclose(f) == 0) && ok;
  if (!ok) err = "write failed: " + path;
  return ok;
}

}  // namespace tinto_data

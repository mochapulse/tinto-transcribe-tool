// WAV writer and retention pruner.
//
// The miniaudio implementation lives in capture_miniaudio.cpp; this file only
// needs the declarations, so MINIAUDIO_IMPLEMENTATION must NOT be defined here.

#include "../vendor/miniaudio.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include "tinto/storage.hpp"
#include "tinto/capture.hpp"

namespace tinto {

namespace fs = std::filesystem;

#ifdef _WIN32
// miniaudio opens files with _wfopen_s, which uses the "secure" sharing mode: a file open for writing
// cannot be read by anyone else, and a file open for reading cannot be written. Jobs need the opposite
// (a transcribe or diarize process reads audio.wav while the record stage appends to it), so on Windows
// the files are opened with explicit sharing and handed to miniaudio through its callback interface.
#include <share.h>

namespace {
ma_result FileWrite(ma_encoder* encoder, const void* data, std::size_t size, std::size_t* written) {
  *written = std::fwrite(data, 1, size, static_cast<FILE*>(encoder->pUserData));
  return *written == size ? MA_SUCCESS : MA_ERROR;
}

int SeekWhence(ma_seek_origin origin) {
  return origin == ma_seek_origin_start ? SEEK_SET
         : origin == ma_seek_origin_current ? SEEK_CUR : SEEK_END;
}

ma_result FileSeek(ma_encoder* encoder, ma_int64 offset, ma_seek_origin origin) {
  return _fseeki64(static_cast<FILE*>(encoder->pUserData), offset, SeekWhence(origin)) == 0
             ? MA_SUCCESS : MA_ERROR;
}

ma_result DecoderRead(ma_decoder* decoder, void* out, std::size_t size, std::size_t* read) {
  *read = std::fread(out, 1, size, static_cast<FILE*>(decoder->pUserData));
  return MA_SUCCESS;
}

ma_result DecoderSeek(ma_decoder* decoder, ma_int64 offset, ma_seek_origin origin) {
  return _fseeki64(static_cast<FILE*>(decoder->pUserData), offset, SeekWhence(origin)) == 0
             ? MA_SUCCESS : MA_ERROR;
}
}  // namespace
#endif

struct WavWriter::Impl {
  ma_encoder encoder{};
#ifdef _WIN32
  FILE* file = nullptr;
#endif
  bool open = false;
  std::uint32_t channels = 1;
  std::uint64_t frames = 0;
};

WavWriter::WavWriter() : impl_(std::make_unique<Impl>()) {}

WavWriter::~WavWriter() { Close(); }

bool WavWriter::Open(const std::string& path, std::uint32_t sample_rate,
                     std::uint32_t channels) {
  Close();
  if (sample_rate == 0 || channels == 0) return false;

  ma_encoder_config config = ma_encoder_config_init(
      ma_encoding_format_wav, ma_format_f32, channels, sample_rate);

  ma_result result;
#ifdef _WIN32
  impl_->file = _wfsopen(fs::path(path).c_str(), L"wb", _SH_DENYWR);
  if (!impl_->file) return false;
  result = ma_encoder_init(FileWrite, FileSeek, impl_->file, &config, &impl_->encoder);
  if (result != MA_SUCCESS) {
    std::fclose(impl_->file);
    impl_->file = nullptr;
  }
#else
  result = ma_encoder_init_file(path.c_str(), &config, &impl_->encoder);
#endif
  if (result != MA_SUCCESS) return false;

  impl_->open = true;
  impl_->channels = channels;
  impl_->frames = 0;
  return true;
}

bool WavWriter::Write(const float* samples, std::size_t frame_count) {
  if (!impl_->open) return false;
  if (frame_count == 0) return true;
  if (samples == nullptr) return false;

  ma_uint64 written = 0;
  const ma_result result =
      ma_encoder_write_pcm_frames(&impl_->encoder, samples,
                                  static_cast<ma_uint64>(frame_count), &written);
  impl_->frames += written;
  return result == MA_SUCCESS && written == frame_count;
}

bool WavWriter::WriteAligned(std::uint64_t start_frame, const float* samples,
                             std::size_t frame_count) {
  if (!impl_->open || impl_->channels != 1 || !samples) return false;
  if (frame_count == 0) return true;
  constexpr std::array<float, 4096> silence{};
  while (impl_->frames < start_frame) {
    const auto gap = std::min<std::uint64_t>(start_frame - impl_->frames, silence.size());
    if (!Write(silence.data(), static_cast<std::size_t>(gap))) return false;
  }
  const auto overlap = std::min<std::uint64_t>(impl_->frames - start_frame, frame_count);
  return Write(samples + overlap, frame_count - static_cast<std::size_t>(overlap));
}

std::uint64_t WavWriter::frames() const { return impl_ ? impl_->frames : 0; }

bool WavWriter::Commit() {
  if (!impl_->open) return false;
  // Canonical header: RIFF(12) + fmt chunk(8+16) + data chunk header(8). The WAV
  // writer test pins this layout.
  constexpr std::uint64_t kDataPos = 44;
  constexpr std::uint64_t kMaxData = 0xFFFFFFFFull - 36;
  ma_encoder& enc = impl_->encoder;
  const std::uint64_t bytes = impl_->frames * impl_->channels * sizeof(float);
  if (bytes > kMaxData) return false;
  const auto put32 = [&](std::uint64_t pos, std::uint32_t v) {
    const unsigned char le[4] = {static_cast<unsigned char>(v & 0xFF),
                                 static_cast<unsigned char>((v >> 8) & 0xFF),
                                 static_cast<unsigned char>((v >> 16) & 0xFF),
                                 static_cast<unsigned char>((v >> 24) & 0xFF)};
    size_t n = 0;
    return enc.onSeek(&enc, static_cast<ma_int64>(pos), ma_seek_origin_start) == MA_SUCCESS &&
           enc.onWrite(&enc, le, sizeof le, &n) == MA_SUCCESS && n == sizeof le;
  };
  const bool ok = put32(4, static_cast<std::uint32_t>(36 + bytes)) &&
                  put32(kDataPos - 4, static_cast<std::uint32_t>(bytes));
  // Seeking flushes the stdio buffer and returns the position to the end.
  const bool back = enc.onSeek(&enc, static_cast<ma_int64>(kDataPos + bytes),
                               ma_seek_origin_start) == MA_SUCCESS;
  return ok && back;
}

void WavWriter::Close() {
  if (!impl_ || !impl_->open) return;
  ma_encoder_uninit(&impl_->encoder);
#ifdef _WIN32
  if (impl_->file) std::fclose(impl_->file);
  impl_->file = nullptr;
#endif
  impl_->open = false;
}

std::vector<float> ReadMonoWav(const fs::path& path) {
  ma_decoder decoder{};
  const auto cfg = ma_decoder_config_init(ma_format_f32, 1, kCaptureSampleRate);
#ifdef _WIN32
  FILE* file = _wfsopen(path.c_str(), L"rb", _SH_DENYNO);
  if (!file) throw std::runtime_error("cannot read audio file");
  const auto result = ma_decoder_init(DecoderRead, DecoderSeek, file, &cfg, &decoder);
  if (result != MA_SUCCESS) std::fclose(file);
#else
  const auto result = ma_decoder_init_file(path.c_str(), &cfg, &decoder);
#endif
  if (result != MA_SUCCESS) throw std::runtime_error("cannot read audio file");
  struct DecoderGuard {
    ma_decoder* decoder;
    ~DecoderGuard() {
#ifdef _WIN32
      FILE* file = static_cast<FILE*>(decoder->pUserData);
      ma_decoder_uninit(decoder);
      if (file) std::fclose(file);
#else
      ma_decoder_uninit(decoder);
#endif
    }
  } guard{&decoder};

  ma_uint64 frames = 0;
  if (ma_decoder_get_length_in_pcm_frames(&decoder, &frames) != MA_SUCCESS ||
      frames == 0 || frames > std::numeric_limits<std::int32_t>::max()) {
    throw std::runtime_error("empty or unsupported audio length");
  }
  std::vector<float> samples(static_cast<std::size_t>(frames));
  ma_uint64 read = 0;
  const auto decoded = ma_decoder_read_pcm_frames(&decoder, samples.data(), frames, &read);
  if ((decoded != MA_SUCCESS && decoded != MA_AT_END) || read == 0) {
    throw std::runtime_error("cannot decode audio file");
  }
  samples.resize(static_cast<std::size_t>(read));
  return samples;
}

std::uintmax_t PruneDirectory(const fs::path& dir,
                              std::uintmax_t max_total_bytes) {
  std::error_code ec;
  if (!fs::is_directory(dir, ec) || ec) return 0;

  struct Entry {
    fs::path path;
    std::uintmax_t size;
    fs::file_time_type mtime;
  };

  std::vector<Entry> files;
  std::uintmax_t total = 0;

  for (fs::directory_iterator it(dir, ec), end; !ec && it != end;
       it.increment(ec)) {
    std::error_code entry_ec;
    if (!it->is_regular_file(entry_ec) || entry_ec) continue;

    const auto size = it->file_size(entry_ec);
    if (entry_ec) continue;
    const auto mtime = it->last_write_time(entry_ec);
    if (entry_ec) continue;

    files.push_back(Entry{it->path(), size, mtime});
    total += size;
  }

  if (total <= max_total_bytes) return 0;

  // Oldest first.
  std::sort(files.begin(), files.end(),
            [](const Entry& a, const Entry& b) { return a.mtime < b.mtime; });

  std::uintmax_t deleted = 0;
  for (const Entry& file : files) {
    if (total <= max_total_bytes) break;
    std::error_code remove_ec;
    if (!fs::remove(file.path, remove_ec) || remove_ec) continue;
    total -= file.size;
    deleted += file.size;
  }
  return deleted;
}

}  // namespace tinto

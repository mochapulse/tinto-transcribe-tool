#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

// Live signal of a recording: the record worker copies every captured block, per source, into a
// ring buffer in shared memory, and a viewer reads the newest samples from it. 16 kHz mono float.
// Nothing goes to disk or the network. See docs/live-signal.md.
//
// Self-contained on purpose: the `tinto_signal` library has no dependency on whisper, sherpa or
// the rest of tinto, so a viewer can link it alone. Only Windows creates and opens mappings;
// elsewhere Writer::Create and Reader::Open return null. The ring itself is portable.
namespace tinto::live {

inline constexpr std::uint32_t kMagic = 0x474E5354;  // "TSNG"
inline constexpr std::uint32_t kLayoutVersion = 1;
inline constexpr std::uint32_t kSampleRate = 16000;
inline constexpr std::size_t kRingFrames = 4 * kSampleRate;  // per source
inline constexpr std::int64_t kStaleAfterMs = 500;

enum class Source { kMicrophone = 0, kSystem = 1 };
inline constexpr std::size_t kSources = 2;

// Shared-memory layout. Change kLayoutVersion with any change here.
struct Channel {
  std::atomic<std::uint64_t> claimed;   // samples the writer has started to store
  std::atomic<std::uint64_t> written;   // running count of samples stored completely
  std::atomic<std::int64_t> write_ms;   // NowMs() of the last write; 0 = none or writer closed
  std::atomic<float> samples[kRingFrames];
};

struct Region {
  std::atomic<std::uint32_t> magic;
  std::uint32_t version;
  std::uint32_t sample_rate;
  std::uint32_t capacity;
  Channel channels[kSources];
};

static_assert(std::atomic<float>::is_always_lock_free &&
                  std::atomic<std::uint64_t>::is_always_lock_free &&
                  std::atomic<std::int64_t>::is_always_lock_free,
              "the ring is shared between processes and needs lock-free atomics");

// Monotonic milliseconds, comparable between processes of one machine.
std::int64_t NowMs() noexcept;

// One writer per region; at most one thread per source at a time. Writing never blocks or
// allocates.
class Writer {
 public:
  // Initializes caller-owned memory, which must outlive the writer.
  explicit Writer(Region& region) noexcept;
  // Marks both sources as closed, so readers go flat at once.
  ~Writer();
  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;

  // Create the mapping of a job. Null when it cannot be created or already exists.
  static std::unique_ptr<Writer> Create(const std::string& job_id);

  // A pause of kStaleAfterMs or more since the last write is stored as silence first.
  void Write(Source source, const float* samples, std::size_t count,
             std::int64_t now_ms = NowMs()) noexcept;

 private:
  Region* region_;
  void* mapping_ = nullptr;  // OS handle when the writer owns a mapping
};

struct Snapshot {
  std::size_t count = 0;  // samples copied to the output, oldest first
  std::uint64_t end = 0;  // running sample count just after the last copied sample
};

// Never writes to the region, so a slow or dead reader cannot affect recording.
class Reader {
 public:
  explicit Reader(const Region& region) noexcept : region_(&region) {}
  ~Reader();
  Reader(const Reader&) = delete;
  Reader& operator=(const Reader&) = delete;

  // Open the mapping of a job. Null when there is none or its layout differs.
  static std::unique_ptr<Reader> Open(const std::string& job_id);

  // Copy the newest samples of a source, at most `max`. Returns nothing (draw it flat) when the
  // source has not been written for kStaleAfterMs. Samples overwritten during the copy are
  // dropped from the front.
  Snapshot Read(Source source, float* out, std::size_t max,
                std::int64_t now_ms = NowMs()) const noexcept;

 private:
  const Region* region_;
  void* mapping_ = nullptr;
};

}  // namespace tinto::live

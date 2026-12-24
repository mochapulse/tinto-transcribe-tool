#include "tinto/app/live_signal.hpp"

#include <algorithm>
#include <chrono>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <iostream>
#endif

namespace tinto::live {
namespace {

constexpr auto kRelaxed = std::memory_order_relaxed;
constexpr auto kAcquire = std::memory_order_acquire;
constexpr auto kRelease = std::memory_order_release;

// Store `count` samples (silence when `samples` is null), keeping the newest kRingFrames. The
// claim is visible before any sample changes, so a reader can tell what was overwritten under it.
void Append(Channel& channel, const float* samples, std::size_t count) noexcept {
  const auto start = channel.written.load(kRelaxed);
  const auto end = start + count;
  channel.claimed.store(end, kRelaxed);
  std::atomic_thread_fence(kRelease);
  for (std::size_t i = count > kRingFrames ? count - kRingFrames : 0; i < count; ++i) {
    channel.samples[(start + i) % kRingFrames].store(samples ? samples[i] : 0.0f, kRelaxed);
  }
  channel.written.store(end, kRelease);
}

#ifdef _WIN32
// "Local\" keeps the mapping inside the user's logon session.
std::wstring MappingName(const std::string& job_id) {
  if (job_id.empty()) return {};
  std::wstring name = L"Local\\tinto-signal-";
  for (const unsigned char c : job_id) {
    if (c < 0x20 || c > 0x7e || c == '\\') return {};
    name += static_cast<wchar_t>(c);
  }
  return name;
}
#endif

}  // namespace

std::int64_t NowMs() noexcept {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

Writer::Writer(Region& region) noexcept : region_(&region) {
  // Storing every sample also touches every page before the audio thread needs it.
  for (auto& channel : region.channels) {
    channel.claimed.store(0, kRelaxed);
    channel.written.store(0, kRelaxed);
    channel.write_ms.store(0, kRelaxed);
    for (auto& sample : channel.samples) sample.store(0.0f, kRelaxed);
  }
  region.version = kLayoutVersion;
  region.sample_rate = kSampleRate;
  region.capacity = static_cast<std::uint32_t>(kRingFrames);
  region.magic.store(kMagic, kRelease);
}

Writer::~Writer() {
  for (auto& channel : region_->channels) channel.write_ms.store(0, kRelease);
#ifdef _WIN32
  if (mapping_) {
    UnmapViewOfFile(region_);
    CloseHandle(mapping_);
  }
#endif
}

void Writer::Write(Source source, const float* samples, std::size_t count,
                   std::int64_t now_ms) noexcept {
  if (!samples || count == 0) return;
  auto& channel = region_->channels[static_cast<std::size_t>(source)];
  const auto last = channel.write_ms.load(kRelaxed);
  if (last != 0 && now_ms - last >= kStaleAfterMs) {
    // Loopback delivers nothing while the system is silent.
    const auto missed = static_cast<std::uint64_t>(now_ms - last) * (kSampleRate / 1000);
    if (missed > count) {
      Append(channel, nullptr,
             static_cast<std::size_t>(std::min<std::uint64_t>(missed - count, kRingFrames)));
    }
  }
  Append(channel, samples, count);
  channel.write_ms.store(now_ms, kRelease);
}

std::unique_ptr<Writer> Writer::Create(const std::string& job_id) {
#ifdef _WIN32
  const auto name = MappingName(job_id);
  if (name.empty()) return nullptr;
  HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                      static_cast<DWORD>(sizeof(Region)), name.c_str());
  void* view = nullptr;
  // Never adopt an existing object: another process may be writing to it.
  if (mapping && GetLastError() != ERROR_ALREADY_EXISTS) {
    view = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(Region));
  }
  if (!view) {
    if (mapping) CloseHandle(mapping);
    std::cerr << "record: the live signal is unavailable\n";
    return nullptr;
  }
  auto writer = std::make_unique<Writer>(*static_cast<Region*>(view));
  writer->mapping_ = mapping;
  return writer;
#else
  (void)job_id;
  return nullptr;
#endif
}

Reader::~Reader() {
#ifdef _WIN32
  if (mapping_) {
    UnmapViewOfFile(region_);
    CloseHandle(mapping_);
  }
#endif
}

std::unique_ptr<Reader> Reader::Open(const std::string& job_id) {
#ifdef _WIN32
  const auto name = MappingName(job_id);
  if (name.empty()) return nullptr;
  HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, name.c_str());
  if (!mapping) return nullptr;
  const auto* region =
      static_cast<const Region*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(Region)));
  if (!region || region->magic.load(kAcquire) != kMagic || region->version != kLayoutVersion ||
      region->sample_rate != kSampleRate || region->capacity != kRingFrames) {
    if (region) UnmapViewOfFile(region);
    CloseHandle(mapping);
    return nullptr;
  }
  auto reader = std::make_unique<Reader>(*region);
  reader->mapping_ = mapping;
  return reader;
#else
  (void)job_id;
  return nullptr;
#endif
}

Snapshot Reader::Read(Source source, float* out, std::size_t max,
                      std::int64_t now_ms) const noexcept {
  const auto& channel = region_->channels[static_cast<std::size_t>(source)];
  const auto last = channel.write_ms.load(kAcquire);
  if (last == 0 || now_ms - last >= kStaleAfterMs) return {};

  const auto end = channel.written.load(kAcquire);
  const auto wanted = static_cast<std::size_t>(
      std::min<std::uint64_t>(end, std::min(max, kRingFrames)));
  const auto start = end - wanted;
  for (std::size_t i = 0; i < wanted; ++i) {
    out[i] = channel.samples[(start + i) % kRingFrames].load(kRelaxed);
  }
  std::atomic_thread_fence(kAcquire);
  const auto claimed = channel.claimed.load(kRelaxed);
  const auto oldest = claimed > kRingFrames ? claimed - kRingFrames : 0;
  if (oldest >= end) return {};
  const auto lost = oldest > start ? static_cast<std::size_t>(oldest - start) : 0;
  if (lost) std::copy(out + lost, out + wanted, out);
  return {wanted - lost, end};
}

}  // namespace tinto::live

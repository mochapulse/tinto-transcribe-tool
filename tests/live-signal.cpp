// Ring tests on plain memory (every platform), plus the named mapping on Windows. Links only
// tinto_signal, which shows a viewer needs nothing else.
#include <atomic>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "tinto/app/live_signal.hpp"

namespace {
int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

using namespace tinto::live;

// Sample number i of the test stream; exact in a float.
float Value(std::uint64_t i) { return static_cast<float>(i % 1000003); }

std::vector<float> Stream(std::uint64_t from, std::size_t n) {
  std::vector<float> out(n);
  for (std::size_t i = 0; i < n; ++i) out[i] = Value(from + i);
  return out;
}

bool Matches(const std::vector<float>& out, const Snapshot& s) {
  for (std::size_t i = 0; i < s.count; ++i) {
    if (out[i] != Value(s.end - s.count + i)) return false;
  }
  return true;
}
}  // namespace

int main() {
  auto region = std::make_unique<Region>();
  std::vector<float> out(kRingFrames + 100);
  {
    Writer writer(*region);
    Reader reader(*region);
    Check(reader.Read(Source::kMicrophone, out.data(), out.size(), 1000).count == 0,
          "nothing before the first write");

    writer.Write(Source::kMicrophone, Stream(0, 160).data(), 160, 1000);
    auto s = reader.Read(Source::kMicrophone, out.data(), out.size(), 1000);
    Check(s.count == 160 && s.end == 160 && Matches(out, s), "first block is read back");
    Check(reader.Read(Source::kSystem, out.data(), out.size(), 1000).count == 0,
          "sources are independent");
    s = reader.Read(Source::kMicrophone, out.data(), 10, 1000);
    Check(s.count == 10 && s.end == 160 && Matches(out, s), "max returns the newest samples");

    // Wrap-around: three times the capacity in blocks that do not divide it.
    std::uint64_t total = 160;
    while (total < 3 * kRingFrames) {
      writer.Write(Source::kMicrophone, Stream(total, 1700).data(), 1700, 1000);
      total += 1700;
    }
    s = reader.Read(Source::kMicrophone, out.data(), out.size(), 1000);
    Check(s.count == kRingFrames && s.end == total && Matches(out, s), "wrap-around keeps order");

    // A block larger than the ring keeps its newest samples and counts all of them.
    writer.Write(Source::kMicrophone, Stream(total, kRingFrames + 7).data(), kRingFrames + 7, 1000);
    total += kRingFrames + 7;
    s = reader.Read(Source::kMicrophone, out.data(), out.size(), 1000);
    Check(s.count == kRingFrames && s.end == total && Matches(out, s), "oversized block");

    // Overwrite detection: the writer has claimed 100 more samples but not published them.
    auto& channel = region->channels[0];
    channel.claimed.store(total + 100);
    s = reader.Read(Source::kMicrophone, out.data(), out.size(), 1000);
    Check(s.count == kRingFrames - 100 && s.end == total && Matches(out, s),
          "samples being overwritten are dropped");
    channel.claimed.store(total + 2 * kRingFrames);
    Check(reader.Read(Source::kMicrophone, out.data(), out.size(), 1000).count == 0,
          "a fully lapped read returns nothing");
    channel.claimed.store(total);

    // Dead writer: the last write gets old.
    Check(reader.Read(Source::kMicrophone, out.data(), out.size(), 1000 + kStaleAfterMs - 1).count > 0,
          "fresh data is returned");
    Check(reader.Read(Source::kMicrophone, out.data(), out.size(), 1000 + kStaleAfterMs).count == 0,
          "stale data reads as flat");

    // A source that pauses (silent loopback) shows silence for the pause, not the old audio.
    const std::vector<float> one(160, 1.0f);
    writer.Write(Source::kSystem, one.data(), one.size(), 2000);
    writer.Write(Source::kSystem, one.data(), one.size(), 3000);
    s = reader.Read(Source::kSystem, out.data(), out.size(), 3000);
    bool silence = s.count == 16160;
    for (std::size_t i = 0; silence && i < s.count; ++i) {
      silence = out[i] == (i < 160 || i >= 16000 ? 1.0f : 0.0f);
    }
    Check(silence, "a pause is stored as silence");
    writer.Write(Source::kMicrophone, one.data(), one.size(), 5000);
  }
  Check(Reader(*region).Read(Source::kMicrophone, out.data(), out.size(), 5000).count == 0,
        "a closed writer reads as flat");

  // Concurrent writer and reader: every sample returned belongs to its position.
  {
    Writer writer(*region);
    Reader reader(*region);
    std::atomic<bool> done{false};
    std::thread producer([&] {
      std::uint64_t total = 0;
      std::vector<float> block(160);
      while (!done.load()) {
        for (auto& v : block) v = Value(total++);
        writer.Write(Source::kMicrophone, block.data(), block.size(), 1);
        if (total % 1600 == 0) std::this_thread::yield();
      }
    });
    int reads = 0, torn = 0;
    for (long attempt = 0; attempt < 2000000 && reads < 2000; ++attempt) {
      const auto s = reader.Read(Source::kMicrophone, out.data(), out.size(), 1);
      if (s.count == 0) continue;
      ++reads;
      if (!Matches(out, s)) ++torn;
    }
    done.store(true);
    producer.join();
    Check(reads > 0, "reader made progress beside the writer");
    Check(torn == 0, "no torn or misplaced sample under concurrency");
  }

#ifdef _WIN32
  {
    const std::string id = "live-signal-test_" + std::to_string(NowMs());
    Check(!Reader::Open(id), "no mapping before the writer");
    auto writer = Writer::Create(id);
    Check(writer != nullptr, "create the mapping");
    Check(!Writer::Create(id), "an existing mapping is not taken over");
    auto reader = Reader::Open(id);
    Check(reader != nullptr, "open the mapping");
    if (writer && reader) {
      writer->Write(Source::kSystem, Stream(0, 160).data(), 160);
      const auto s = reader->Read(Source::kSystem, out.data(), out.size());
      Check(s.count == 160 && Matches(out, s), "read through the mapping");
      writer.reset();
      Check(reader->Read(Source::kSystem, out.data(), out.size()).count == 0,
            "flat after the writer is gone");
    }
    reader.reset();
    writer.reset();
    Check(!Reader::Open(id), "the mapping vanishes with its handles");
    Check(!Writer::Create("..\\escape"), "a job ID cannot choose the namespace");
  }
#else
  Check(!Writer::Create("job") && !Reader::Open("job"), "nothing is published here");
#endif

  if (failures) return 1;
  std::cout << "live-signal: ok\n";
  return 0;
}

#include <chrono>
#include <cstring>
#include <iostream>
#include <thread>
#include <vector>

#include "bench/sampler.hpp"
#include "check.hpp"

using namespace tinto::bench;

int main() {
  VramInfo v;
  CHECK(ParseVramLine("4096, 1200, 2896", &v));
  CHECK(v.available);
  CHECK_EQ(v.total_mb, std::int64_t(4096));
  CHECK_EQ(v.used_mb, std::int64_t(1200));
  CHECK_EQ(v.free_mb, std::int64_t(2896));
  VramInfo bad;
  CHECK(!ParseVramLine("", &bad));
  CHECK(!ParseVramLine("command not found", &bad));
  CHECK(!bad.available);

  CHECK(ProcessRssBytes() > 0);
  CHECK(FreeRamBytes() > 0);
  CHECK(TotalRamBytes() >= FreeRamBytes());
  // nvidia-smi may be absent: this must simply report unavailable, never fail.
  const VramInfo live = QueryVram();
  std::cout << "vram available: " << (live.available ? "yes" : "no") << "\n";

  // The sampler sees a 64 MiB allocation that is touched and released before Stop().
  PeakSampler sampler(5, 100);
  sampler.Start();
  const std::int64_t before = ProcessRssBytes();
  {
    std::vector<char> big(64u << 20);
    std::memset(big.data(), 1, big.size());
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
  }
  sampler.Stop();
  CHECK(sampler.PeakRssBytes() >= before + (48 << 20));
  TEST_MAIN_END();
}

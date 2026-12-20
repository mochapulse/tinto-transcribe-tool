#pragma once
// Peak RAM / VRAM sampling. RAM: /proc (Linux) or GetProcessMemoryInfo (Windows).
// VRAM: nvidia-smi when present; absent tools simply report "unavailable".

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace tinto::bench {

struct VramInfo {
  bool available = false;
  std::int64_t total_mb = 0;
  std::int64_t used_mb = 0;
  std::int64_t free_mb = 0;
};

// Resident set size of this process in bytes; 0 when unknown.
std::int64_t ProcessRssBytes();
// Available physical memory in bytes; 0 when unknown.
std::int64_t FreeRamBytes();
// Total physical memory in bytes; 0 when unknown.
std::int64_t TotalRamBytes();
// First GPU as reported by nvidia-smi; `available` is false when it is missing or fails.
VramInfo QueryVram();
// Parses one `nvidia-smi --query-gpu=memory.total,memory.used,memory.free` CSV line.
bool ParseVramLine(const std::string& line, VramInfo* info);

// Device-wide utilization; -1 means a missing or invalid reading. Times are monotonic
// milliseconds since sampling began. Samples more than 1500 ms apart break a streak.
struct GpuSample { std::int64_t elapsed_ms; int percent; };
bool GpuSaturated(const std::vector<GpuSample>& samples);
int QueryGpuUtilization();

// Samples RSS (every `interval_ms`) and VRAM (every `vram_every` RSS samples) on a thread
// between Start() and Stop(). Peak VRAM is the growth over the used VRAM at Start().
class PeakSampler {
 public:
  explicit PeakSampler(int interval_ms = 20, int vram_every = 10);
  ~PeakSampler();
  void Start();
  void Stop();
  std::int64_t PeakRssBytes() const { return peak_rss_.load(); }
  // 0 when VRAM is unavailable; check vram_available().
  std::int64_t PeakVramGrowthMb() const { return peak_vram_growth_mb_.load(); }
  const std::vector<GpuSample>& GpuSamples() const { return gpu_samples_; }
  bool vram_available() const { return vram_available_.load(); }

 private:
  void Loop();
  int interval_ms_;
  int vram_every_;
  std::atomic<bool> running_{false};
  std::atomic<std::int64_t> peak_rss_{0};
  std::atomic<std::int64_t> peak_vram_growth_mb_{0};
  std::atomic<bool> vram_available_{false};
  std::int64_t baseline_vram_mb_ = 0;
  std::vector<GpuSample> gpu_samples_;
  std::thread thread_;
};

}  // namespace tinto::bench

#include "bench/sampler.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#else
#include <unistd.h>
#endif

namespace tinto::bench {
namespace {

#ifdef _WIN32
FILE* OpenPipe(const char* command) { return _popen(command, "r"); }
int ClosePipe(FILE* pipe) { return _pclose(pipe); }
const char* kVramCommand =
    "nvidia-smi --query-gpu=memory.total,memory.used,memory.free --format=csv,noheader,nounits 2>NUL";
#else
FILE* OpenPipe(const char* command) { return popen(command, "r"); }
int ClosePipe(FILE* pipe) { return pclose(pipe); }
const char* kVramCommand =
    "nvidia-smi --query-gpu=memory.total,memory.used,memory.free --format=csv,noheader,nounits "
    "2>/dev/null";
#endif

#ifndef _WIN32
// Reads "Key:   123 kB" from /proc/meminfo; returns bytes or 0.
std::int64_t MeminfoBytes(const std::string& key) {
  std::ifstream in("/proc/meminfo");
  std::string line;
  while (std::getline(in, line)) {
    if (line.compare(0, key.size(), key) == 0 && line.size() > key.size() && line[key.size()] == ':') {
      std::istringstream fields(line.substr(key.size() + 1));
      std::int64_t kb = 0;
      fields >> kb;
      return kb * 1024;
    }
  }
  return 0;
}
#endif

}  // namespace

std::int64_t ProcessRssBytes() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS counters;
  if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) return 0;
  return static_cast<std::int64_t>(counters.WorkingSetSize);
#else
  std::ifstream in("/proc/self/statm");
  std::int64_t size_pages = 0, resident_pages = 0;
  if (!(in >> size_pages >> resident_pages)) return 0;
  return resident_pages * static_cast<std::int64_t>(sysconf(_SC_PAGESIZE));
#endif
}

std::int64_t FreeRamBytes() {
#ifdef _WIN32
  MEMORYSTATUSEX status;
  status.dwLength = sizeof(status);
  if (!GlobalMemoryStatusEx(&status)) return 0;
  return static_cast<std::int64_t>(status.ullAvailPhys);
#else
  return MeminfoBytes("MemAvailable");
#endif
}

std::int64_t TotalRamBytes() {
#ifdef _WIN32
  MEMORYSTATUSEX status;
  status.dwLength = sizeof(status);
  if (!GlobalMemoryStatusEx(&status)) return 0;
  return static_cast<std::int64_t>(status.ullTotalPhys);
#else
  return MeminfoBytes("MemTotal");
#endif
}

bool ParseVramLine(const std::string& line, VramInfo* info) {
  std::string cleaned = line;
  std::replace(cleaned.begin(), cleaned.end(), ',', ' ');
  std::istringstream fields(cleaned);
  std::int64_t total = 0, used = 0, free_mb = 0;
  if (!(fields >> total >> used >> free_mb) || total <= 0) return false;
  info->available = true;
  info->total_mb = total;
  info->used_mb = used;
  info->free_mb = free_mb;
  return true;
}

VramInfo QueryVram() {
  VramInfo info;
  FILE* pipe = OpenPipe(kVramCommand);
  if (!pipe) return info;
  char buffer[256];
  std::string first;
  if (std::fgets(buffer, sizeof(buffer), pipe)) first = buffer;
  ClosePipe(pipe);
  if (!ParseVramLine(first, &info)) return VramInfo();
  return info;
}

int QueryGpuUtilization() {
#ifdef _WIN32
  const char* cmd = "nvidia-smi --query-gpu=utilization.gpu --format=csv,noheader,nounits 2>NUL";
#else
  const char* cmd = "nvidia-smi --query-gpu=utilization.gpu --format=csv,noheader,nounits 2>/dev/null";
#endif
  FILE* pipe = OpenPipe(cmd);
  if (!pipe) return -1;
  char line[128] = {};
  bool read = std::fgets(line, sizeof(line), pipe) != nullptr;
  int status = ClosePipe(pipe);
  int value = -1;
  std::istringstream input(line);
  if (!read || status != 0 || !(input >> value) || value < 0 || value > 100) return -1;
  return value;
}

bool GpuSaturated(const std::vector<GpuSample>& samples) {
  std::int64_t start = -1, previous = -1;
  for (const auto& sample : samples) {
    if (sample.percent < 98 || sample.percent > 100 || sample.elapsed_ms <= previous ||
        (previous >= 0 && sample.elapsed_ms - previous > 1500)) start = -1;
    if (sample.percent >= 98 && sample.percent <= 100) {
      if (start < 0) start = sample.elapsed_ms;
      if (sample.elapsed_ms - start >= 10000) return true;
    }
    previous = sample.elapsed_ms;
  }
  return false;
}

PeakSampler::PeakSampler(int interval_ms, int vram_every)
    : interval_ms_(interval_ms), vram_every_(vram_every) {}

PeakSampler::~PeakSampler() { Stop(); }

void PeakSampler::Start() {
  if (running_.exchange(true)) return;
  gpu_samples_.clear();
  peak_rss_ = ProcessRssBytes();
  peak_vram_growth_mb_ = 0;
  const VramInfo vram = QueryVram();
  vram_available_ = vram.available;
  baseline_vram_mb_ = vram.used_mb;
  thread_ = std::thread([this] { Loop(); });
}

void PeakSampler::Stop() {
  if (!running_.exchange(false)) return;
  if (thread_.joinable()) thread_.join();
  // One last reading so a spike right before Stop() is not lost.
  peak_rss_ = std::max<std::int64_t>(peak_rss_.load(), ProcessRssBytes());
  if (vram_available_) {
    const VramInfo vram = QueryVram();
    if (vram.available) {
      peak_vram_growth_mb_ =
          std::max<std::int64_t>(peak_vram_growth_mb_.load(), vram.used_mb - baseline_vram_mb_);
    }
  }
}

void PeakSampler::Loop() {
  int tick = 0;
  const auto start = std::chrono::steady_clock::now();
  auto next_gpu = start;
  while (running_) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= next_gpu) {
      const int utilization = QueryGpuUtilization();
      const auto sampled = std::chrono::steady_clock::now();
      gpu_samples_.push_back({std::chrono::duration_cast<std::chrono::milliseconds>(sampled - start).count(), utilization});
      next_gpu = sampled + std::chrono::seconds(1);
    }
    peak_rss_ = std::max<std::int64_t>(peak_rss_.load(), ProcessRssBytes());
    if (vram_available_ && ++tick % std::max(1, vram_every_) == 0) {
      const VramInfo vram = QueryVram();
      if (vram.available) {
        peak_vram_growth_mb_ =
            std::max<std::int64_t>(peak_vram_growth_mb_.load(), vram.used_mb - baseline_vram_mb_);
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(interval_ms_));
  }
}

}  // namespace tinto::bench

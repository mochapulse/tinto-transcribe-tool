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

PeakSampler::PeakSampler(int interval_ms, int vram_every)
    : interval_ms_(interval_ms), vram_every_(vram_every) {}

PeakSampler::~PeakSampler() { Stop(); }

void PeakSampler::Start() {
  if (running_.exchange(true)) return;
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
  while (running_) {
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

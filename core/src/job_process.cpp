#include "tinto/job_process.hpp"

#include <fstream>
#include <system_error>
#include <thread>

#include "tinto/daemon.hpp"
#include "tinto/job_store.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace tinto::jobs {

std::filesystem::path StagePidPath(const std::string& job_id, Stage stage) {
  return JobDir(job_id) / (std::string(ToString(stage)) + ".pid");
}

namespace {

std::int32_t ReadPidFile(const std::filesystem::path& file) {
  std::ifstream in(file);
  long long value = 0;
  if (!in || !(in >> value)) return 0;
  if (value <= 0 || value > INT32_MAX) return 0;
  return static_cast<std::int32_t>(value);
}

std::filesystem::path LaunchedPath(const std::string& job_id, Stage stage) {
  return JobDir(job_id) / (std::string(ToString(stage)) + ".launched");
}

}  // namespace

std::int32_t ReadStagePid(const std::string& job_id, Stage stage) {
  return ReadPidFile(StagePidPath(job_id, stage));
}

std::filesystem::path WorkerMarkerPath(const std::string& job_id, Stage stage) {
  return JobDir(job_id) / (std::string(ToString(stage)) + ".worker");
}

bool ClaimWorkerMarker(const std::string& job_id, Stage stage) {
  const auto file = WorkerMarkerPath(job_id, stage);
  const auto self = CurrentProcessIdentifier();
  const auto named = ReadPidFile(file);
  if (named != self && named > 0 && ProcessExists(named)) return false;
  return WriteFileAtomic(file, std::to_string(self) + "\n");
}

void ReleaseWorkerMarker(const std::string& job_id, Stage stage) {
  const auto file = WorkerMarkerPath(job_id, stage);
  if (ReadPidFile(file) != CurrentProcessIdentifier()) return;
  std::error_code ec;
  std::filesystem::remove(file, ec);
}

bool LaunchedWorkerDied(const std::string& job_id, Stage stage) {
  const auto pid = ReadPidFile(WorkerMarkerPath(job_id, stage));
  return pid > 0 && !ProcessExists(pid) && !IsStageWorkerAlive(job_id, stage);
}

bool HasLiveWorker(const std::string& job_id, Stage stage) {
  if (IsStageWorkerAlive(job_id, stage)) return true;
  const auto pid = ReadPidFile(WorkerMarkerPath(job_id, stage));
  return pid > 0 && ProcessExists(pid);
}

void MarkStageLaunched(const std::string& job_id, Stage stage) {
  std::ofstream(LaunchedPath(job_id, stage), std::ios::trunc) << "1\n";
}

bool WasStageLaunched(const std::string& job_id, Stage stage) {
  std::error_code ec;
  return std::filesystem::exists(LaunchedPath(job_id, stage), ec);
}

bool IsStageWorkerAlive(const std::string& job_id, Stage stage) {
  const auto pid = ReadStagePid(job_id, stage);
  return pid > 0 && IsProcessAlive(pid);
}

bool RequestStageStop(const std::string& job_id, Stage stage) {
  const auto pid = ReadStagePid(job_id, stage);
  return pid > 0 && IsProcessAlive(pid) && SendStop(pid);
}

bool WaitStageWorkerExit(const std::string& job_id, Stage stage,
                         std::chrono::milliseconds timeout) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (IsStageWorkerAlive(job_id, stage)) {
    if (std::chrono::steady_clock::now() >= deadline) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  }
  return true;
}

StagePidFile::StagePidFile(const std::string& job_id, Stage stage)
    : path_(StagePidPath(job_id, stage)) {
  std::ofstream out(path_, std::ios::trunc);
#ifdef _WIN32
  out << GetCurrentProcessId() << "\n";
#else
  out << getpid() << "\n";
#endif
  out.close();
  ok_ = static_cast<bool>(out);
}

StagePidFile::~StagePidFile() {
  if (ok_) {
    std::error_code ec;
    std::filesystem::remove(path_, ec);
  }
}

}  // namespace tinto::jobs

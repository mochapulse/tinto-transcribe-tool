#include "tinto/whisper_info.hpp"
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <spawn.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif
#ifdef TINTO_WITH_WHISPER
#include <ggml-backend.h>
#endif
namespace tinto {
bool ProbeWhisperCudaInProcess() {
#ifdef TINTO_WITH_WHISPER
  LoadWhisperBackendsForProbe();
  for (size_t i = 0; i < ggml_backend_dev_count(); ++i) {
    auto dev = ggml_backend_dev_get(i);
    const char* name = ggml_backend_reg_name(ggml_backend_dev_backend_reg(dev));
    if (!name || std::string(name) != "CUDA" || ggml_backend_dev_type(dev) != GGML_BACKEND_DEVICE_TYPE_GPU) continue;
    // The product uses Whisper's default GPU device. Establish that this same
    // device can initialize before loading CUDA inside the worker.
    auto backend = ggml_backend_dev_init(dev, nullptr);
    if (!backend) return false;
    ggml_backend_free(backend);
    return true;
  }
#endif
  return false;
}
CudaProbeResult ProbeWhisperCudaIsolated() {
  std::filesystem::path dir;
#ifdef _WIN32
  wchar_t buffer[32768]; DWORD n = GetModuleFileNameW(nullptr, buffer, 32768);
  if (n && n < 32768) dir = std::filesystem::path(buffer).parent_path();
  auto exe = dir / L"tinto-cuda-probe.exe";
  if (dir.empty()) return {false, "probe executable location unavailable"};
  std::wstring cmd = L"\"" + exe.wstring() + L"\"";
  STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
  if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return {false, "probe process unavailable"};
  DWORD wait = WaitForSingleObject(pi.hProcess, 10000), status = 1;
  if (wait == WAIT_OBJECT_0) {
    GetExitCodeProcess(pi.hProcess, &status);
  } else {
    TerminateProcess(pi.hProcess, 1);
  }
  CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
  if (wait == WAIT_TIMEOUT) return {false, "probe timed out"};
  if (wait != WAIT_OBJECT_0) return {false, "probe process failed"};
  return status == 0 ? CudaProbeResult{true, "CUDA backend available"} : CudaProbeResult{false, "CUDA backend unavailable"};
#else
  std::error_code ec; auto exe_path = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (ec) return {false, "probe executable location unavailable"};
  auto exe = exe_path.parent_path() / "tinto-cuda-probe";
  std::string path = exe.string(); char* argv[] = {path.data(), nullptr}; pid_t pid;
  if (posix_spawn(&pid, path.c_str(), nullptr, nullptr, argv, environ) != 0) return {false, "probe process unavailable"};
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10); int status = 0;
  while (std::chrono::steady_clock::now() < deadline) {
    const auto result = waitpid(pid, &status, WNOHANG);
    if (result == pid) return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? CudaProbeResult{true, "CUDA backend available"} : CudaProbeResult{false, "CUDA backend unavailable"};
    if (result < 0 && errno != EINTR) return {false, "probe process failed"};
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  kill(pid, SIGKILL);
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  return {false, "probe timed out"};
#endif
}
}

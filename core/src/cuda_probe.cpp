#include "tinto/whisper_info.hpp"

#include <cerrno>
#include <chrono>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif
#ifdef TINTO_WITH_WHISPER
#include <ggml-backend.h>
#endif

namespace tinto {
namespace {

namespace fs = std::filesystem;
constexpr int kProcessUnavailable = -1;
constexpr int kProcessFailed = -2;
constexpr int kProcessTimeout = -3;

int RunProbe(bool hardware, const fs::path& directory) {
#ifdef _WIN32
  wchar_t buffer[32768];
  const DWORD length = GetModuleFileNameW(nullptr, buffer, 32768);
  if (!length || length >= 32768) return kProcessUnavailable;
  const auto exe = fs::path(buffer).parent_path() / L"tinto-cuda-probe.exe";
  std::wstring command = L"\"" + exe.wstring() + L"\"";
  if (hardware) command += L" --hardware";
  if (!directory.empty()) command += L" --module-dir \"" + directory.wstring() + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                      nullptr, nullptr, &startup, &process)) return kProcessUnavailable;
  const DWORD wait = WaitForSingleObject(process.hProcess, 10000);
  DWORD status = 1;
  if (wait == WAIT_OBJECT_0) {
    GetExitCodeProcess(process.hProcess, &status);
  } else {
    TerminateProcess(process.hProcess, 1);
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  if (wait == WAIT_TIMEOUT) return kProcessTimeout;
  return wait == WAIT_OBJECT_0 && status < 256 ? static_cast<int>(status) : kProcessFailed;
#else
  std::error_code error;
  const auto executable = fs::read_symlink("/proc/self/exe", error);
  if (error) return kProcessUnavailable;
  std::string path = (executable.parent_path() / "tinto-cuda-probe").string();
  std::string flag = hardware ? "--hardware" : "--module-dir";
  auto module_dir = directory.string();
  char* argv[] = {path.data(), hardware || !directory.empty() ? flag.data() : nullptr,
                  directory.empty() ? nullptr : module_dir.data(), nullptr};
  pid_t pid;
  if (posix_spawn(&pid, path.c_str(), nullptr, nullptr, argv, environ) != 0)
    return kProcessUnavailable;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  int status = 0;
  while (std::chrono::steady_clock::now() < deadline) {
    const auto result = waitpid(pid, &status, WNOHANG);
    if (result == pid) return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    if (result < 0 && errno != EINTR) return kProcessFailed;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  kill(pid, SIGKILL);
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  return kProcessTimeout;
#endif
}

}  // namespace

bool ProbeWhisperCudaInProcess(const fs::path& directory) {
#ifdef TINTO_WITH_WHISPER
  LoadWhisperBackendsForProbe(directory);
  for (size_t i = 0; i < ggml_backend_dev_count(); ++i) {
    auto device = ggml_backend_dev_get(i);
    const char* name = ggml_backend_reg_name(ggml_backend_dev_backend_reg(device));
    if (!name || std::string(name) != "CUDA" ||
        ggml_backend_dev_type(device) != GGML_BACKEND_DEVICE_TYPE_GPU) continue;
    // Match the first CUDA device used by Whisper.
    auto backend = ggml_backend_dev_init(device, nullptr);
    if (!backend) return false;
    ggml_backend_free(backend);
    return true;
  }
#else
  (void)directory;
#endif
  return false;
}

CudaProbeResult ProbeWhisperCudaIsolated(const fs::path& directory) {
  switch (RunProbe(false, directory)) {
    case 0: return {true, "CUDA backend available"};
    case kProcessUnavailable: return {false, "probe process unavailable"};
    case kProcessFailed: return {false, "probe process failed"};
    case kProcessTimeout: return {false, "probe timed out"};
    default: return {false, "CUDA backend unavailable"};
  }
}

CudaDriverStatus ProbeCudaDriverIsolated() {
  const auto status = RunProbe(true, {});
  switch (static_cast<CudaDriverStatus>(status)) {
    case CudaDriverStatus::kCompatible:
    case CudaDriverStatus::kNoDriver:
    case CudaDriverStatus::kNoDevice:
    case CudaDriverStatus::kOldDriver:
    case CudaDriverStatus::kUnsupportedDevice:
      return static_cast<CudaDriverStatus>(status);
    default: return CudaDriverStatus::kUnavailable;
  }
}

CudaDriverStatus ProbeCudaDriverInProcess() {
  // The helper can query the driver on a CPU build without the CUDA toolkit or runtime.
#ifdef _WIN32
  const auto driver = LoadLibraryExW(L"nvcuda.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  const auto symbol = [driver](const char* name) { return GetProcAddress(driver, name); };
  using Query = int (WINAPI*)(int*);
  using Init = int (WINAPI*)(unsigned);
  using DeviceGet = int (WINAPI*)(int*, int);
  using Attribute = int (WINAPI*)(int*, int, int);
#else
  const auto driver = dlopen("libcuda.so.1", RTLD_NOW | RTLD_LOCAL);
  const auto symbol = [driver](const char* name) { return dlsym(driver, name); };
  using Query = int (*)(int*);
  using Init = int (*)(unsigned);
  using DeviceGet = int (*)(int*, int);
  using Attribute = int (*)(int*, int, int);
#endif
  // The driver stays loaded until this helper exits.
  if (!driver) return CudaDriverStatus::kNoDriver;
  const auto version = reinterpret_cast<Query>(symbol("cuDriverGetVersion"));
  const auto init = reinterpret_cast<Init>(symbol("cuInit"));
  const auto get = reinterpret_cast<DeviceGet>(symbol("cuDeviceGet"));
  const auto attribute = reinterpret_cast<Attribute>(symbol("cuDeviceGetAttribute"));
  if (!version || !init || !get || !attribute) return CudaDriverStatus::kUnavailable;
  int driver_version = 0;
  if (version(&driver_version) != 0) return CudaDriverStatus::kUnavailable;
  const auto initialized = init(0);
  if (initialized == 100) return CudaDriverStatus::kNoDevice;
  if (driver_version < 13000) return CudaDriverStatus::kOldDriver;
  if (initialized != 0) return CudaDriverStatus::kUnavailable;
  int device = 0, major = 0, minor = 0;
  // CUDA Driver API attributes for compute capability major and minor.
  if (get(&device, 0) != 0) return CudaDriverStatus::kNoDevice;
  if (attribute(&major, 75, device) != 0 || attribute(&minor, 76, device) != 0)
    return CudaDriverStatus::kUnavailable;

  // Keep in sync with the add-on build's CUDA architectures (native cubins).
  constexpr int architectures[] = {75, 80, 86, 89, 90, 100, 120};
  for (const int architecture : architectures) {
    if (major == architecture / 10 && minor >= architecture % 10)
      return CudaDriverStatus::kCompatible;
  }
  return CudaDriverStatus::kUnsupportedDevice;
}

}  // namespace tinto

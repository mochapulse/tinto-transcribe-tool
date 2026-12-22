#include "tinto/whisper_info.hpp"

#include "tinto/cuda_addon.hpp"

#ifdef TINTO_WITH_WHISPER
#include <whisper.h>
#ifdef TINTO_GGML_BACKEND_DL
#include <ggml-backend.h>
#include <mutex>
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#endif
#endif

namespace tinto {

#ifdef TINTO_GGML_BACKEND_DL
namespace {
std::filesystem::path LibraryDirectory() {
  std::filesystem::path directory;
#ifdef _WIN32
  HMODULE module = nullptr;
  wchar_t module_path[32768];
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&ggml_backend_load), &module)) {
    const DWORD length = GetModuleFileNameW(module, module_path, 32768);
    if (length && length < 32768) directory = std::filesystem::path(module_path).parent_path();
  }
#else
  Dl_info info{};
  if (dladdr(reinterpret_cast<void*>(&ggml_backend_load), &info) && info.dli_fname)
    directory = std::filesystem::path(info.dli_fname).parent_path();
#endif
  return directory;
}

void LoadModule(const std::filesystem::path& directory, const char* name) {
  if (!directory.is_absolute()) return;
  const auto path = directory / name;
  std::error_code error;
  if (std::filesystem::is_regular_file(path, error)) ggml_backend_load(path.u8string().c_str());
}

#ifdef _WIN32
constexpr char kCpuModule[] = "ggml-cpu.dll";
constexpr char kCudaModule[] = "ggml-cuda.dll";
#else
constexpr char kCpuModule[] = "libggml-cpu.so";
constexpr char kCudaModule[] = "libggml-cuda.so";
#endif
}  // namespace
#endif

void LoadWhisperCpuBackend() {
#ifdef TINTO_GGML_BACKEND_DL
  static std::once_flag loaded;
  std::call_once(loaded, [] { LoadModule(LibraryDirectory(), kCpuModule); });
#endif
}

void LoadWhisperBackendsForProbe(const std::filesystem::path& directory) {
  LoadWhisperCpuBackend();
#ifdef TINTO_GGML_BACKEND_DL
  LoadModule(directory.empty() ? LibraryDirectory() : directory, kCudaModule);
#else
  (void)directory;
#endif
}

void LoadWhisperBackends() {
  LoadWhisperCpuBackend();
#ifdef TINTO_GGML_BACKEND_DL
  static std::once_flag checked;
  std::call_once(checked, [] {
    const auto directory = CudaAddonDirectory();
    if (!directory.empty() && ProbeWhisperCudaIsolated(directory).available) {
      LoadModule(directory, kCudaModule);
    } else if (ProbeWhisperCudaIsolated().available) {
      LoadModule(LibraryDirectory(), kCudaModule);
    }
  });
#endif
}

std::string WhisperBuildInfo() {
#ifdef TINTO_WITH_WHISPER
  const char* info = whisper_print_system_info();
  return info != nullptr ? std::string(info) : std::string();
#else
  return std::string();
#endif
}

}  // namespace tinto

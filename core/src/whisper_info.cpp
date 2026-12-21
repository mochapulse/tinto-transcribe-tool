#include "tinto/whisper_info.hpp"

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
void LoadModules(bool use_cuda) {
    std::filesystem::path directory;
#ifdef _WIN32
    HMODULE module = nullptr;
    wchar_t path[32768];
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&ggml_backend_load), &module)) {
      const DWORD length = GetModuleFileNameW(module, path, 32768);
      if (length && length < 32768) directory = std::filesystem::path(path).parent_path();
    }
    const char* cpu = "ggml-cpu.dll";
    const char* cuda = "ggml-cuda.dll";
#else
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(&ggml_backend_load), &info) && info.dli_fname)
      directory = std::filesystem::path(info.dli_fname).parent_path();
    const char* cpu = "libggml-cpu.so";
    const char* cuda = "libggml-cuda.so";
#endif
    if (directory.empty()) return;
    for (const char* name : {cpu, cuda}) {
      if (name == cuda && !use_cuda) continue;
      const auto path = directory / name;
      if (std::filesystem::is_regular_file(path)) ggml_backend_load(path.string().c_str());
    }
}
}
#endif
void LoadWhisperBackendsForProbe() {
#ifdef TINTO_GGML_BACKEND_DL
  LoadModules(true);
#endif
}
void LoadWhisperBackends() {
#ifdef TINTO_GGML_BACKEND_DL
  static std::once_flag loaded;
  std::call_once(loaded, [] { LoadModules(ProbeWhisperCudaIsolated().available); });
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

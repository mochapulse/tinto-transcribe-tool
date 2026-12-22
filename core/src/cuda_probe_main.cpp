#include <filesystem>
#include <string_view>

#include "tinto/whisper_info.hpp"

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--hardware")
    return static_cast<int>(tinto::ProbeCudaDriverInProcess());
  if (argc == 3 && std::string_view(argv[1]) == "--module-dir") {
    const auto directory = std::filesystem::u8path(argv[2]);
    return directory.is_absolute() && tinto::ProbeWhisperCudaInProcess(directory) ? 0 : 1;
  }
  return argc == 1 && tinto::ProbeWhisperCudaInProcess() ? 0 : 1;
}

#include "tinto/whisper_info.hpp"
#include <string>
int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const auto result = tinto::ProbeWhisperCudaIsolated();
  return !result.available && result.reason == std::string(argv[1]) ? 0 : 1;
}

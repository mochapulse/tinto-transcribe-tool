#include "tinto/whisper_info.hpp"
#include <iostream>
int main() {
  const auto result = tinto::ProbeWhisperCudaIsolated();
  if (result.available || result.reason.empty()) {
    std::cerr << "CPU-only probe must report CUDA unavailable with a reason\n";
    return 1;
  }
  return 0;
}

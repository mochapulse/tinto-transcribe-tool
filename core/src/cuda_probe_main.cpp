#include "tinto/whisper_info.hpp"
int main() { return tinto::ProbeWhisperCudaInProcess() ? 0 : 1; }

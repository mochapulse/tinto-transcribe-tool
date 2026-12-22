#include <cstdlib>
#include <cstring>

namespace {

bool Is(const char* value) {
  const char* fixture = std::getenv("TINTO_TEST_CUDA_DRIVER");
  return fixture && std::strcmp(fixture, value) == 0;
}

}  // namespace

extern "C" {

int cuDriverGetVersion(int* version) {
  *version = Is("old") ? 12080 : 13010;
  return 0;
}

int cuInit(unsigned) { return Is("no-device") ? 100 : 0; }

int cuDeviceGet(int* device, int ordinal) {
  *device = ordinal;
  return 0;
}

int cuDeviceGetAttribute(int* value, int attribute, int) {
  *value = attribute == 75 ? (Is("unsupported") ? 6 : 8) : 6;
  return 0;
}

}

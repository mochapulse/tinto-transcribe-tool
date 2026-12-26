// Which capture device a recording's `--device` text selects. No device is touched.
#include <cstddef>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

// Defined in core/src/capture_miniaudio.cpp.
namespace tinto {
std::optional<std::size_t> MatchCaptureInput(const std::vector<std::string>& names,
                                             const std::vector<bool>& monitors,
                                             const std::string& wanted);
}

static int g_failures = 0;
#define CHECK(expr)                                                             \
  do {                                                                          \
    if (!(expr)) {                                                              \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " #expr "\n"; \
      ++g_failures;                                                             \
    }                                                                           \
  } while (0)

int main() {
  using tinto::MatchCaptureInput;
  // PulseAudio and PipeWire: a sink and a microphone can share a description.
  const std::vector<std::string> names = {"Monitor of Built-in Audio Analog Stereo",
                                          "Built-in Audio Analog Stereo", "USB Mic 2", "USB Mic"};
  const std::vector<bool> monitors = {true, false, false, false};
  const auto match = [&](const std::string& wanted) {
    return MatchCaptureInput(names, monitors, wanted);
  };
  CHECK(match("Built-in Audio Analog Stereo") == 1);
  CHECK(match("built-in") == 1);
  // A monitor is still selected when only monitors match, or by its full name.
  CHECK(match("monitor of") == 0);
  CHECK(match("Monitor of Built-in Audio Analog Stereo") == 0);
  // A full name wins over an earlier device that contains it; a part takes the first.
  CHECK(match("usb mic") == 3);
  CHECK(match("USB") == 2);
  CHECK(!match("absent"));
  if (g_failures) return 1;
  std::cout << "capture match tests passed\n";
  return 0;
}

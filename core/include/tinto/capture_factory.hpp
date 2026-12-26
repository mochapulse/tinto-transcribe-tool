#pragma once

#include <memory>
#include <string>
#include <vector>

#include "tinto/capture.hpp"

namespace tinto {

struct CaptureProbe {
  std::string backend;
  unsigned inputs = 0;
  unsigned outputs = 0;
  bool enumerated = false;
};

// List audio endpoints without opening a capture or playback stream.
CaptureProbe ProbeCapture();

// Names of the input devices a recording can select (a `--device` substring matches them),
// without opening any. Sink monitors are left out: they are the system source. Empty when
// there is none or the audio system cannot be reached.
std::vector<std::string> ListCaptureInputs();

// Creates the shared miniaudio capture implementation.
std::unique_ptr<ICapture> MakeCapture();

}  // namespace tinto

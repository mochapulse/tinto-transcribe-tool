#pragma once

#include "tinto/app/services.hpp"

namespace tinto::app {

// The product services: whisper.cpp and sherpa-onnx models, and the capture, VAD gate and
// job recorder pipeline. `capture` replaces the microphone/loopback source (a file source
// plugs in here); empty uses the shared miniaudio capture.
Services MakeRealServices(CaptureFactory capture = {});

}  // namespace tinto::app

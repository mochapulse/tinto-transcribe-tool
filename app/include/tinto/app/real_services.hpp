#pragma once

#include <functional>

#include "tinto/app/services.hpp"

namespace tinto::app {

// The product services: whisper.cpp and sherpa-onnx models, and the capture, VAD gate and
// job recorder pipeline. `capture` replaces the microphone/loopback source (a file source
// plugs in here); empty uses the shared miniaudio capture. When `source_finished` is set and
// returns true the recording ends by itself (a file source reaching its end).
Services MakeRealServices(CaptureFactory capture = {}, std::function<bool()> source_finished = {});

}  // namespace tinto::app

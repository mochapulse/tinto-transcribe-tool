#pragma once

#include <filesystem>

#include "tinto/app/services.hpp"

namespace tinto::app {

// An audio file replayed as the record stage's audio source: no device, no sound. The real
// record stage (mixer, VAD gate, job recorder, time map, audio.wav) runs on it, and the
// recording ends by itself when the file ends. The first 20 s of the file are delivered at once
// and the rest in real time (the capture mixer holds 30 s), so a short file replays quickly.
struct FileSourceOptions {
  std::filesystem::path wav;
};

// Product record backend fed from a file. `models` is the model factory to pair it with
// (real or fake). Needs the VAD model, like any recording.
Services MakeFileSourceServices(std::shared_ptr<IModelFactory> models,
                                const FileSourceOptions& options);

}  // namespace tinto::app

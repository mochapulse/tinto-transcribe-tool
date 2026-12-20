#pragma once

#include <chrono>
#include <memory>

#include "tinto/app/services.hpp"

// Stand-in models for the sandbox: deterministic transcription and diarization with a
// configurable delay per transcription window and diarization chunk, so a stage can be
// stopped, resumed or killed while it runs.
namespace tinto::sandbox {

std::shared_ptr<tinto::app::IModelFactory> MakeFakeModels(std::chrono::milliseconds delay);

}  // namespace tinto::sandbox

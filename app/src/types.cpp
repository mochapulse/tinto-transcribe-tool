#include "tinto/app/types.hpp"

#include "tinto/version.hpp"

namespace tinto::app {

const char* ToString(Stage stage) {
  switch (stage) {
    case Stage::kRecord: return "record";
    case Stage::kTranscribe: return "transcribe";
    case Stage::kDiarize: return "diarize";
  }
  return "record";
}

std::optional<Stage> ParseStage(const std::string& name) {
  for (const Stage s : kAllStages) {
    if (name == ToString(s)) return s;
  }
  return std::nullopt;
}

const char* ToString(Source source) {
  switch (source) {
    case Source::kInput: return "input";
    case Source::kSystem: return "system";
    case Source::kBoth: return "both";
    case Source::kDefault: break;
  }
  return "default";
}

std::optional<Source> ParseSource(const std::string& name) {
  if (name == "input") return Source::kInput;
  if (name == "system") return Source::kSystem;
  if (name == "both") return Source::kBoth;
  return std::nullopt;
}

std::string RecordOptionsError(Source source, const std::string& device) {
  if (source == Source::kSystem && !device.empty()) {
    return "--device selects an input and cannot be used with --source system";
  }
  return {};
}

const char* ToString(DeleteTarget target) {
  switch (target) {
    case DeleteTarget::kJob: return "job";
    case DeleteTarget::kTranscript: return "transcript";
    case DeleteTarget::kAudio: return "audio";
  }
  return "job";
}

std::optional<DeleteTarget> ParseDeleteTarget(const std::string& name) {
  if (name == "transcript") return DeleteTarget::kTranscript;
  if (name == "audio") return DeleteTarget::kAudio;
  return std::nullopt;
}

Outcome Usage(std::string message) { return {ErrorKind::kUsage, std::move(message)}; }
Outcome Failure(std::string message) { return {ErrorKind::kFailed, std::move(message)}; }

const char* Version() { return tinto::kVersion; }

}  // namespace tinto::app

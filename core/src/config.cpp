#include "tinto/config.hpp"

namespace tinto {

Config DefaultConfig() { return Config{}; }

void MergeProfile(Config& cfg, const Profile& profile) {
  if (cfg.threads == 0) {
    cfg.threads = profile.threads_batch;
  }
  if (cfg.lang == Config{}.lang) {
    cfg.lang = profile.lang;
  }
  if (cfg.backend == Backend::kLocal) {
    if (profile.backend == "groq") cfg.backend = Backend::kGroq;
    else if (profile.backend == "local") cfg.backend = Backend::kLocal;
  }
  if (cfg.transcription_model.empty()) {
    cfg.transcription_model = profile.transcription_model;
  }
  if (cfg.diarization_model.empty()) {
    cfg.diarization_model = profile.diarization_model;
  }
}

const char* ToString(Quality q) {
  switch (q) {
    case Quality::kBase:   return "base";
    case Quality::kSmall:  return "small";
    case Quality::kMedium: return "medium";
    case Quality::kTurbo:  return "turbo";
  }
  return "unknown";
}

const char* ToString(Backend b) {
  switch (b) {
    case Backend::kLocal: return "local";
    case Backend::kGroq:  return "groq";
  }
  return "unknown";
}

}  // namespace tinto

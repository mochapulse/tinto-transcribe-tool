#pragma once

#include <string>

#include "tinto/capture.hpp"
#include "tinto/profile.hpp"

// Runtime configuration. Precedence (resolved by the CLI):
//   CLI flag  >  machine profile (~/.tinto/profile.json)  >  built-in default.
namespace tinto {

enum class Quality { kBase, kSmall, kMedium, kTurbo };
enum class Backend { kLocal, kGroq };

struct Config {
  int threads = 0;                    // 0 = auto (physical cores, see profile)
  std::string device;                 // input device substring; empty = default source
  CaptureSelection source = CaptureSelection::kDefault;
  Backend backend = Backend::kLocal;
  std::string lang = "es";
  bool foreground = false;            // record -f: do not daemonize
  // One model per stage (plan D9). Empty = not set by a flag; MergeProfile
  // fills it from the profile. An empty value after the merge means the
  // built-in default of the caller.
  std::string transcription_model;
  std::string diarization_model;
};

// Built-in defaults (lowest precedence).
Config DefaultConfig();

// Overlay profile defaults onto cfg. Only fields that cfg still has at their
// built-in default are overwritten; anything already changed (e.g. by a CLI
// flag applied before this call) is left alone.
void MergeProfile(Config& cfg, const Profile& profile);

// Human-readable names (for status output / logging).
const char* ToString(Quality q);
const char* ToString(Backend b);

}  // namespace tinto

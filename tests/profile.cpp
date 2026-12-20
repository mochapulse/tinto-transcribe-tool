// Machine profile persistence and precedence (plan T17, D9, D14).
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "tinto/bench_table.hpp"
#include "tinto/config.hpp"
#include "tinto/models.hpp"
#include "tinto/paths.hpp"
#include "tinto/profile.hpp"

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

void SetEnv(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  Check(tinto::DefaultInferenceThreads(0) == 1, "unknown cores use one thread");
  Check(tinto::DefaultInferenceThreads(1) == 1, "one core uses one thread");
  Check(tinto::DefaultInferenceThreads(2) == 1, "two cores reserve one");
  Check(tinto::DefaultInferenceThreads(5) == 4, "five cores reserve one");
  Check(tinto::DefaultInferenceThreads(6) == 4, "six cores reserve two");
  Check(tinto::DefaultInferenceThreads(8) == 6, "eight cores reserve two");
  const std::filesystem::path home = argv[1];
  std::filesystem::remove_all(home);
  std::filesystem::create_directories(home);
  SetEnv("TINTO_HOME", home.string());
  SetEnv("TINTO_BENCH_TABLE", (home / "missing-table.json").string());

  // A profile written before D9 (live/batch split, window) is not read: ProfileProblem
  // names the file and the removed key, and no migration exists.
  {
    std::ofstream out(tinto::paths::profile(), std::ios::trunc);
    out << R"({
  "schema": 1,
  "generated": "2026-01-01T00:00:00Z",
  "hardware": {"os": "Linux", "distro": "arch", "cpu": "x", "cores_physical": 8,
               "threads_logical": 16, "ram_gb": 15, "avx2": true, "gpu": "g", "accel": "cpu"},
  "defaults": {"quality_live": "small", "quality_batch": "large-v3-turbo", "threads_live": 6,
               "threads_batch": 8, "window_sec": 30, "overlap_sec": 5, "storage_mode3": "ram",
               "format": "wav", "backend": "local", "diarize": false, "lang": "es"}
})";
  }
  Check(!tinto::ReadProfile().has_value(), "an old profile.json is not read");
  const std::string problem = tinto::ProfileProblem();
  Check(problem.rfind("ERROR: ", 0) == 0, "the old profile gives an ERROR");
  Check(problem.find(tinto::paths::profile().string()) != std::string::npos,
        "the ERROR names the profile file");
  Check(problem.find("defaults.quality_live") != std::string::npos,
        "the ERROR names the removed key");
  Check(problem.find("tinto init") != std::string::npos && problem.find("never migrates") != std::string::npos,
        "the ERROR names the fix and says nothing is migrated");

  // Garbage and a file missing a required key are errors too; a missing file is not.
  {
    std::ofstream(tinto::paths::profile(), std::ios::trunc) << "not json";
    Check(tinto::ProfileProblem().find("not a tinto profile") != std::string::npos, "garbage is an ERROR");
    std::ofstream(tinto::paths::profile(), std::ios::trunc)
        << R"({"hardware": {}, "defaults": {"lang": "es"}})";
    Check(tinto::ProfileProblem().find("missing a required key") != std::string::npos,
          "a missing key is an ERROR");
    std::filesystem::remove(tinto::paths::profile());
    Check(tinto::ProfileProblem().empty() && !tinto::ReadProfile(), "no profile is not an error");
  }

  // A profile produced by the v0.3.0 writer has no runtime capability field.
  {
    std::ofstream out(tinto::paths::profile(), std::ios::trunc);
    out << R"({"schema":1,"generated":"2026-12-20T00:00:00Z",
      "hardware":{"os":"Windows","distro":"n/a","cpu":"i5","cores_physical":8,
        "threads_logical":12,"ram_gb":15,"vram_mb":4096,"avx2":true,"gpu":"RTX 3050","accel":"cuda"},
      "defaults":{"transcription_model":"ggml-medium-q5_0",
        "diarization_model":"sherpa-pyannote-3.0-titanet-small","decision_source":"bench-table",
        "threads_batch":8,"format":"wav","backend":"local","diarize":false,
        "word_timestamps":false,"lang":"es"}})";
    out.close();
    auto historical = tinto::ReadProfile();
    Check(historical.has_value(), "v0.3.0 profile remains readable");
    if (historical) {
      Check(!historical->gpu_backend_available, "historical profile cannot assert runtime GPU availability");
      Check(historical->transcription_model == "ggml-medium-q5_0" && historical->lang == "es",
            "historical profile preserves model and language");
      tinto::WriteProfile(*historical);
      auto rewritten = tinto::ReadProfile();
      Check(rewritten && !rewritten->gpu_backend_available && rewritten->accel == "cuda" &&
            rewritten->transcription_model == historical->transcription_model &&
            rewritten->diarization_model == historical->diarization_model &&
            rewritten->decision_source == historical->decision_source && rewritten->lang == historical->lang,
            "rewriting v0.3.0 profile preserves settings without enabling GPU");
    }
  }

  // Write then read back: the new fields round-trip and no live key is written.
  {
    tinto::Profile p;
    p.os = "Linux";
    p.distro = "arch";
    p.cpu = "cpu";
    p.cores_physical = 4;
    p.threads_logical = 8;
    p.ram_gb = 16;
    p.vram_mb = 4096;
    p.gpu = "gpu";
    p.accel = "cuda";
    p.gpu_backend_available = true;
    p.transcription_model = "model-a";
    p.diarization_model = "model-b";
    p.decision_source = "bench-table";
    p.threads_batch = 4;
    tinto::WriteProfile(p);
    const auto back = tinto::ReadProfile();
    Check(back.has_value(), "a written profile reads back");
    if (back) {
      Check(back->vram_mb == 4096, "vram_mb round-trips");
      Check(!back->gpu_backend_available, "runtime GPU capability is never restored from profile");
      Check(back->transcription_model == "model-a" && back->diarization_model == "model-b",
            "model identifiers round-trip");
      Check(back->decision_source == "bench-table", "decision source round-trips");
      Check(tinto::ProfileProblem().empty(), "a written profile has no problem");
    }
    std::ifstream in(tinto::paths::profile());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Check(text.find("gpu_backend_available") == std::string::npos, "runtime GPU capability is never persisted");
    for (const char* removed : {"quality_live", "quality_batch", "threads_live", "window_sec"}) {
      Check(text.find(removed) == std::string::npos, std::string("profile no longer writes ") + removed);
    }
  }

  // Without a table, DetectAndDecide uses the built-in default table and says so.
  {
    const tinto::Profile p = tinto::DetectAndDecide();
    Check(p.decision_source == "built-in default table", "no table -> built-in default table");
    Check(!p.transcription_model.empty(), "built-in pick has a transcription model");
    Check(p.diarization_model == tinto::kBuiltinDiarizationModel, "built-in diarization model");
  }

  // Precedence: CLI flag > machine profile > built-in default.
  {
    tinto::Profile p;
    p.transcription_model = "from-profile";
    p.diarization_model = "diar-from-profile";
    p.threads_batch = 6;
    p.lang = "en";

    tinto::Config only_default = tinto::DefaultConfig();
    Check(only_default.transcription_model.empty() && only_default.lang == "es" &&
              only_default.threads == 0,
          "built-in default: no model, lang es, auto threads");

    tinto::Config from_profile = tinto::DefaultConfig();
    tinto::MergeProfile(from_profile, p);
    Check(from_profile.transcription_model == "from-profile", "profile beats the default (model)");
    Check(from_profile.diarization_model == "diar-from-profile", "profile beats the default (diarization)");
    Check(from_profile.threads == 6 && from_profile.lang == "en", "profile beats the default (threads, lang)");

    tinto::Config from_flag = tinto::DefaultConfig();
    from_flag.transcription_model = "from-flag";
    from_flag.threads = 2;
    from_flag.lang = "fr";
    tinto::MergeProfile(from_flag, p);
    Check(from_flag.transcription_model == "from-flag", "flag beats the profile (model)");
    Check(from_flag.threads == 2 && from_flag.lang == "fr", "flag beats the profile (threads, lang)");
    Check(from_flag.diarization_model == "diar-from-profile", "unset flag still takes the profile");
  }

  // Table picks resolve to the exact ggml file; size names keep working.
  {
    const auto models = tinto::paths::models_dir();
    std::filesystem::create_directories(models);
    for (const char* name : {"ggml-large-v3.bin", "ggml-large-v3-q5_0.bin",
                             "ggml-large-v3-turbo-q5_0.bin", "ggml-large-v3-turbo-q8_0.bin",
                             "ggml-small-q5_1.bin", "ggml-base-q5_1.bin"}) {
      std::ofstream(models / name) << "x";
    }
    const auto file = [&](const std::string& id, bool& known) {
      return std::filesystem::path(tinto::FindAsrModelById(id, known)).filename().string();
    };
    bool known = false;
    Check(file("large-v3", known) == "ggml-large-v3.bin" && known, "large-v3 -> its own file");
    Check(file("large-v3-q5_0", known) == "ggml-large-v3-q5_0.bin", "large-v3-q5_0 exact");
    Check(file("large-v3-turbo-q8_0", known) == "ggml-large-v3-turbo-q8_0.bin",
          "large-v3-turbo-q8_0 exact (not the q5_0 turbo)");
    Check(file("large-v3-turbo-q5_0", known) == "ggml-large-v3-turbo-q5_0.bin", "turbo q5_0 exact");
    Check(file("small", known) == "ggml-small-q5_1.bin" && known, "size name small falls back");
    Check(file("base", known) == "ggml-base-q5_1.bin", "size name base falls back");
    Check(file("turbo", known).find("turbo") != std::string::npos, "size name turbo falls back");
    known = true;
    Check(file("large-v3-turbo-q4_0", known).empty() && known,
          "a pinned quantization that is missing is not replaced by another one");
    Check(file("medium", known).empty() && known, "known size without a file -> empty, known");
    known = true;
    Check(file("whisper-xl", known).empty() && !known, "unknown id is reported unknown");
  }

  std::filesystem::remove_all(home);
  if (failures == 0) std::cout << "profile: all checks passed\n";
  return failures == 0 ? 0 : 1;
}

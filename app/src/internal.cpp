#include "internal.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "json.hpp"
#include "tinto/job_process.hpp"
#include "tinto/job_store.hpp"
#include "tinto/job_update.hpp"
#include "tinto/profile.hpp"
#include "tinto/timestamp.hpp"

namespace tinto::app::internal {

namespace fs = std::filesystem;

tinto::Stage ToCore(Stage stage) {
  switch (stage) {
    case Stage::kRecord: return tinto::Stage::kRecord;
    case Stage::kTranscribe: return tinto::Stage::kTranscribe;
    case Stage::kDiarize: return tinto::Stage::kDiarize;
  }
  return tinto::Stage::kRecord;
}

bool ValidId(const std::string& id) {
  constexpr char kTimestampPattern[] = "dddd-dd-dd_dd-dd-dd.ddd";
  if (id.size() == sizeof kTimestampPattern - 1 && id[19] == '.') {
    for (std::size_t i = 0; i < id.size(); ++i) {
      const char expected = kTimestampPattern[i];
      if (expected == 'd' ? id[i] < '0' || id[i] > '9' : id[i] != expected) return false;
    }
    return true;
  }
  return !id.empty() && id.size() <= 64 &&
         std::all_of(id.begin(), id.end(), [](unsigned char c) {
           return std::isalnum(c) || c == '-' || c == '_';
         });
}

std::optional<tinto::Job> FindJob(const std::string& command, const std::string& id,
                                  std::string& error) {
  auto job = ValidId(id) ? tinto::jobs::LoadJob(id) : std::nullopt;
  if (job) return job;
  error = command + ": job " + id + " not found";
  // A job.json of another format version cannot be read; say so and name the fix. No
  // migration exists. The tinto version that created a job never matters, only its format.
  std::error_code ec;
  if (ValidId(id) && fs::is_regular_file(tinto::jobs::JobFile(id), ec)) {
    std::ifstream in(tinto::jobs::JobFile(id), std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto doc = nlohmann::json::parse(text, nullptr, false);
    const auto dir = tinto::jobs::JobDir(id);
#ifdef _WIN32
    const std::string remove = "rmdir /s /q \"" + dir.string() + "\"";
#else
    const std::string remove = "rm -rf '" + dir.string() + "'";
#endif
    const auto version = doc.is_object() ? doc.find("version") : doc.end();
    const bool has_version = doc.is_object() && version != doc.end();
    const bool right_format = has_version && version->is_number_integer() &&
                              version->get<int>() == tinto::kJobFormatVersion;
    // Any job.json that cannot be read is a format problem: another version, or a file that
    // does not match this format. Name the file's job and the fix; never try to repair it.
    error = command + ": ERROR: job " + id + " has " +
            (right_format ? std::string("a job.json that does not match job store format ") +
                                std::to_string(tinto::kJobFormatVersion)
                          : "an unsupported job store format (" +
                                (has_version ? version->dump() : std::string("no version")) +
                                "; this tinto reads format " +
                                std::to_string(tinto::kJobFormatVersion) + ")") +
            " and tinto never migrates jobs. Remove it with: " + remove;
  }
  return std::nullopt;
}

StageView ViewOf(const tinto::Job& job, tinto::Stage stage) {
  const auto& s = job.stage(stage);
  StageView v;
  v.state = tinto::ToString(s.state);
  v.percent = s.percent;
  v.error = s.error;
  v.backend = s.backend;
  if (s.state == tinto::JobState::kRunning) {
    if (tinto::jobs::IsStageWorkerAlive(job.id, stage)) {
      v.pid = tinto::jobs::ReadStagePid(job.id, stage);
    } else {
      v.state = tinto::ToString(tinto::JobState::kFailed);
      v.interrupted = true;
      v.error = "interrupted: the worker process is not running";
    }
  }
  if (stage == tinto::Stage::kTranscribe) v.model = job.transcription_model;
  if (stage == tinto::Stage::kDiarize) v.model = job.diarization_model;
  return v;
}

JobSummary SummaryOf(const tinto::Job& job) {
  JobSummary summary;
  summary.id = job.id;
  summary.name = job.name;
  summary.audio_deleted = job.audio_deleted;
  summary.auto_process = AutomaticProcessing(job);
  summary.created = job.created;
  if (const auto instant = tinto::time::ParseUtc(job.created))
    summary.created_local = tinto::time::FormatLocal(*instant);
  for (const auto stage : tinto::kAllStages) {
    summary.stages[static_cast<std::size_t>(stage)] = ViewOf(job, stage);
  }
  return summary;
}

bool AutomaticProcessing(const tinto::Job& job) {
  const auto config = nlohmann::json::parse(job.config_snapshot, nullptr, false);
  if (!config.is_object()) return false;
  const auto option = config.find("auto_process");
  return option != config.end() && option->is_boolean() && option->get<bool>();
}

bool ReadyForAutomaticDiarization(const tinto::Job& job) {
  const bool recorded =
      (job.record.state == tinto::JobState::kComplete && job.record.percent == 100.0) ||
      tinto::jobs::RecordInterrupted(job.id);
  return recorded && job.transcribe.state == tinto::JobState::kComplete && job.transcribe.percent == 100.0;
}

bool ReportStageLaunchFailure(const std::string& id, tinto::Stage stage, const Outcome& outcome) {
  if (outcome.ok()) return false;
  const auto message = outcome.message.empty()
      ? std::string("could not start ") + tinto::ToString(stage) : outcome.message;
  const bool recorded = tinto::jobs::UpdateJob(id, [&](tinto::Job& job) {
    if (job.stage(stage).state != tinto::JobState::kPending ||
        !tinto::TransitionStage(job, stage, tinto::JobState::kRunning)) return false;
    return tinto::TransitionStage(job, stage, tinto::JobState::kFailed, message);
  });
  if (recorded) std::cerr << message << '\n';
  return recorded;
}

bool ClaimCompletionAlert(const std::string& id) {
  bool claimed = false;
  // Under the job lock; the edit returns false because job.json itself does not change.
  tinto::jobs::UpdateJob(id, [&](tinto::Job& job) {
    for (const auto stage : tinto::kAllStages) {
      if (job.stage(stage).state != tinto::JobState::kComplete) return false;
    }
    const std::string runs = job.transcribe.checkpoint + "\n" + job.diarize.checkpoint + "\n";
    const auto file = tinto::jobs::JobDir(id) / "alerted";
    std::string told;
    {  // closed before the file is replaced: Windows refuses to rename over an open one
      std::ifstream in(file, std::ios::binary);
      told.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (told != runs) claimed = tinto::jobs::WriteFileAtomic(file, runs);
    return false;
  });
  return claimed;
}

bool ClaimInterruptedAlert(const std::string& id, tinto::Stage stage) {
  bool claimed = false;
  // Checked again under the job lock: a worker records its final state before it removes its
  // PID file, so a stage still running here without a live worker really was interrupted.
  tinto::jobs::UpdateJob(id, [&](tinto::Job& job) {
    if (job.stage(stage).state != tinto::JobState::kRunning ||
        tinto::jobs::IsStageWorkerAlive(id, stage)) {
      return false;
    }
    const std::string crash = std::to_string(tinto::jobs::ReadStagePid(id, stage)) + "\n" +
                              job.stage(stage).checkpoint + "\n";
    const auto file = tinto::jobs::JobDir(id) / (std::string(tinto::ToString(stage)) + ".interrupted");
    std::string told;
    {
      std::ifstream in(file, std::ios::binary);
      told.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (told != crash) claimed = tinto::jobs::WriteFileAtomic(file, crash);
    return false;
  });
  return claimed;
}

std::string Percent(double percent, int decimals) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%.*f%%", decimals, percent);
  return buf;
}

Outcome ProfileGate(const std::string& command) {
  const auto problem = tinto::ProfileProblem();
  return problem.empty() ? Outcome{} : Failure(command + ": " + problem);
}

tinto::Config StageConfig(const std::string& model_flag) {
  tinto::Config cfg = tinto::DefaultConfig();
  cfg.transcription_model = model_flag;
  if (const auto profile = tinto::ReadProfile()) tinto::MergeProfile(cfg, *profile);
  return cfg;
}

std::string TakeEnv(const char* name) {
  std::string value;
#ifdef _WIN32
  char* buffer = nullptr;
  std::size_t size = 0;
  if (_dupenv_s(&buffer, &size, name) == 0 && buffer) value = buffer;
  free(buffer);
  _putenv_s(name, "");
#else
  if (const char* v = std::getenv(name)) value = v;
  unsetenv(name);
#endif
  return value;
}

void SetEnv(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

std::filesystem::path WorkerExecutable(const std::filesystem::path& override_path,
                                       std::string& error) {
  if (!override_path.empty()) return override_path;
  fs::path self;
#ifdef _WIN32
  std::wstring buffer(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  if (length > 0 && length < buffer.size()) self = fs::path(buffer.substr(0, length));
  const char* name = "tinto.exe";
#else
  std::error_code link_error;
  self = fs::read_symlink("/proc/self/exe", link_error);
  if (link_error) self.clear();
  const char* name = "tinto";
#endif
  if (self.empty()) {
    error = "cannot locate the running executable to find its sibling tinto";
    return {};
  }
  const auto sibling = self.parent_path() / name;
  std::error_code ec;
  if (!fs::is_regular_file(sibling, ec)) {
    error = "cannot find the tinto executable at " + sibling.string();
    return {};
  }
  return sibling;
}

}  // namespace tinto::app::internal

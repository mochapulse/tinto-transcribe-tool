#include "tinto/job.hpp"

#include "json.hpp"

namespace tinto {

namespace {
using json = nlohmann::ordered_json;

const char* const kStageNames[] = {"record", "transcribe", "diarize"};
const char* const kStateNames[] = {"pending", "running", "paused", "complete", "failed"};

json StageToJson(const StageStatus& s) {
  json out{{"state", ToString(s.state)}, {"percent", s.percent},
           {"checkpoint", s.checkpoint}, {"error", s.error}};
  if (!s.backend.empty()) out["backend"] = s.backend;
  return out;
}

bool StageFromJson(const json& j, StageStatus& out) {
  if (!j.is_object()) return false;
  const auto state = j.find("state");
  const auto percent = j.find("percent");
  const auto checkpoint = j.find("checkpoint");
  const auto error = j.find("error");
  if (state == j.end() || !state->is_string() || percent == j.end() ||
      !percent->is_number() || checkpoint == j.end() || !checkpoint->is_string() ||
      error == j.end() || !error->is_string()) {
    return false;
  }
  const auto parsed = ParseJobState(state->get<std::string>());
  const double pct = percent->get<double>();
  if (!parsed || !(pct >= 0.0 && pct <= 100.0)) return false;
  out.state = *parsed;
  out.percent = pct;
  out.checkpoint = checkpoint->get<std::string>();
  out.error = error->get<std::string>();
  const auto backend = j.find("backend");
  if (backend != j.end() && backend->is_string()) out.backend = backend->get<std::string>();
  return true;
}

bool GetString(const json& j, const char* key, std::string& out) {
  const auto it = j.find(key);
  if (it == j.end() || !it->is_string()) return false;
  out = it->get<std::string>();
  return true;
}
}  // namespace

const char* ToString(Stage stage) { return kStageNames[static_cast<int>(stage)]; }
const char* ToString(JobState state) { return kStateNames[static_cast<int>(state)]; }

std::optional<Stage> ParseStage(const std::string& name) {
  for (Stage s : kAllStages) {
    if (name == ToString(s)) return s;
  }
  return std::nullopt;
}

std::optional<JobState> ParseJobState(const std::string& name) {
  for (JobState s : kAllJobStates) {
    if (name == ToString(s)) return s;
  }
  return std::nullopt;
}

bool CanTransition(JobState from, JobState to) {
  switch (from) {
    case JobState::kPending:
      return to == JobState::kRunning;
    case JobState::kRunning:
      return to == JobState::kPaused || to == JobState::kComplete ||
             to == JobState::kFailed;
    case JobState::kPaused:
      return to == JobState::kRunning || to == JobState::kFailed;
    case JobState::kFailed:
      return to == JobState::kRunning;
    case JobState::kComplete:
      return false;
  }
  return false;
}

StageStatus& Job::stage(Stage s) {
  switch (s) {
    case Stage::kRecord: return record;
    case Stage::kTranscribe: return transcribe;
    case Stage::kDiarize: return diarize;
  }
  return record;
}

const StageStatus& Job::stage(Stage s) const {
  return const_cast<Job*>(this)->stage(s);
}

bool TransitionStage(Job& job, Stage s, JobState to, const std::string& error) {
  StageStatus& st = job.stage(s);
  if (!CanTransition(st.state, to)) return false;
  st.state = to;
  if (to == JobState::kRunning || to == JobState::kComplete) st.error.clear();
  if (to == JobState::kComplete) st.percent = 100.0;
  if (to == JobState::kFailed) st.error = error;
  return true;
}

std::string ToJson(const Job& job) {
  json stages = json::object();
  for (Stage s : kAllStages) stages[ToString(s)] = StageToJson(job.stage(s));
  const json doc = {{"version", job.version},
                    {"tinto_version", job.tinto_version},
                    {"id", job.id},
                    {"created", job.created},
                    {"config", job.config_snapshot},
                    {"committed_frames", job.committed_frames},
                    {"models",
                     {{"transcription", job.transcription_model},
                      {"diarization", job.diarization_model}}},
                    {"stages", stages}};
  return doc.dump(2) + "\n";
}

std::optional<Job> FromJson(const std::string& text) {
  json doc = json::parse(text, nullptr, /*allow_exceptions=*/false);
  if (doc.is_discarded() || !doc.is_object()) return std::nullopt;

  Job job;
  const auto version = doc.find("version");
  if (version == doc.end() || !version->is_number_integer() ||
      version->get<int>() != kJobFormatVersion) {
    return std::nullopt;
  }
  job.version = kJobFormatVersion;
  if (!GetString(doc, "tinto_version", job.tinto_version) ||
      !GetString(doc, "id", job.id) || job.id.empty() ||
      !GetString(doc, "created", job.created) ||
      !GetString(doc, "config", job.config_snapshot)) {
    return std::nullopt;
  }
  const auto frames = doc.find("committed_frames");
  if (frames == doc.end() || !frames->is_number_unsigned()) return std::nullopt;
  job.committed_frames = frames->get<std::uint64_t>();

  const auto models = doc.find("models");
  if (models == doc.end() || !models->is_object() ||
      !GetString(*models, "transcription", job.transcription_model) ||
      !GetString(*models, "diarization", job.diarization_model)) {
    return std::nullopt;
  }
  const auto stages = doc.find("stages");
  if (stages == doc.end() || !stages->is_object()) return std::nullopt;
  for (Stage s : kAllStages) {
    const auto it = stages->find(ToString(s));
    if (it == stages->end() || !StageFromJson(*it, job.stage(s))) return std::nullopt;
  }
  return job;
}

}  // namespace tinto

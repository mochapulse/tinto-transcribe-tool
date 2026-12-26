#include "tinto/app/client.hpp"

#include <cstdlib>

#include "json.hpp"

namespace tinto::client {

namespace {

using json = nlohmann::json;

app::Outcome Failed(std::string message) { return {app::ErrorKind::kFailed, std::move(message)}; }

const char* const kStageNames[] = {"record", "transcribe", "diarize"};

template <typename T>
T Get(const json& object, const char* key, T fallback) {
  const auto it = object.find(key);
  if (it == object.end()) return fallback;
  if constexpr (std::is_same_v<T, std::string>) {
    return it->is_string() ? it->template get<std::string>() : fallback;
  } else if constexpr (std::is_same_v<T, bool>) {
    return it->is_boolean() ? it->template get<bool>() : fallback;
  } else {
    return it->is_number() ? it->template get<T>() : fallback;
  }
}

app::JobSummary ParseJob(const json& doc) {
  app::JobSummary job;
  job.valid = false;
  if (!doc.is_object()) return job;
  job.id = Get<std::string>(doc, "id", "");
  job.created = Get<std::string>(doc, "created", "");
  job.valid = Get(doc, "valid", false);
  job.name = Get<std::string>(doc, "name", "");
  job.audio_deleted = Get(doc, "audio_deleted", false);
  job.auto_process = Get(doc, "auto_process", false);
  const auto stages = doc.find("stages");
  if (stages == doc.end() || !stages->is_object()) return job;
  for (std::size_t i = 0; i < job.stages.size(); ++i) {
    const auto it = stages->find(kStageNames[i]);
    if (it == stages->end() || !it->is_object()) continue;
    auto& stage = job.stages[i];
    stage.state = Get<std::string>(*it, "state", "pending");
    stage.percent = Get(*it, "percent", 0.0);
    stage.error = Get<std::string>(*it, "error", "");
    stage.interrupted = Get(*it, "interrupted", false);
    stage.pid = Get<std::int32_t>(*it, "pid", 0);
  }
  return job;
}

std::vector<std::string> Strings(const json& object, const char* key) {
  std::vector<std::string> out;
  const auto it = object.find(key);
  if (it == object.end() || !it->is_array()) return out;
  for (const auto& item : *it) {
    if (item.is_string()) out.push_back(item.get<std::string>());
  }
  return out;
}

std::vector<app::RunInfo> ParseRuns(const json& object, const char* key) {
  std::vector<app::RunInfo> out;
  const auto it = object.find(key);
  if (it == object.end() || !it->is_array()) return out;
  for (const auto& item : *it) {
    if (!item.is_object()) continue;
    app::RunInfo run;
    run.run_id = Get<std::string>(item, "run_id", "");
    run.model = Get<std::string>(item, "model", "");
    run.state = Get<std::string>(item, "state", "");
    run.started = Get<std::string>(item, "started", "");
    run.finished = Get<std::string>(item, "finished", "");
    run.latest = Get(item, "latest", false);
    run.speakers = Get(item, "speakers", 0);
    run.path = Get<std::string>(item, "path", "");
    out.push_back(std::move(run));
  }
  return out;
}

}  // namespace

// One request and its answer. `result` is an object only when the outcome is ok or a use case
// failed; otherwise `outcome` says what went wrong with the channel or the protocol.
struct Client::Call {
  json result = json::object();
  app::Outcome outcome;

  Call(Client& client, const char* method, json params) {
    const int id = ++client.next_id_;
    json request = {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}};
    if (!params.is_null()) request["params"] = std::move(params);
    std::string line;
    json reply;
    bool sent = !client.broken_ && client.transport_.WriteLine(request.dump());
    for (;;) {
      if (!sent || !client.transport_.ReadLine(line)) {
        client.broken_ = true;
        outcome = Failed("tinto did not answer");
        return;
      }
      reply = json::parse(line, nullptr, false);
      // Progress notifications come before the answer.
      if (!reply.is_object() || reply.contains("id") ||
          Get<std::string>(reply, "method", "") != "progress") {
        break;
      }
      if (const auto note = reply.find("params");
          note != reply.end() && note->is_object() && client.progress_) {
        client.progress_(Get<std::string>(*note, "line", ""));
      }
    }
    if (!reply.is_object() || Get(reply, "id", -1) != id) {
      client.broken_ = true;
      outcome = Failed("tinto sent an unexpected answer");
      return;
    }
    if (const auto error = reply.find("error"); error != reply.end() && error->is_object()) {
      outcome = Failed(Get<std::string>(*error, "message", "tinto refused the request"));
      return;
    }
    const auto found = reply.find("result");
    if (found == reply.end() || !found->is_object()) {
      client.broken_ = true;
      outcome = Failed("tinto sent an unexpected answer");
      return;
    }
    result = *found;
    const auto use_case = result.find("outcome");
    if (use_case != result.end() && use_case->is_object() && !Get(*use_case, "ok", false)) {
      outcome = Failed(Get<std::string>(*use_case, "message", ""));
      if (outcome.message.empty()) outcome.message = std::string(method) + " failed";
    }
  }
};

app::Outcome Client::Handshake(const std::string& version) {
  return Call(*this, "protocol_version", {{"version", version}}).outcome;
}

app::JobsResult Client::Jobs() {
  Call call(*this, "jobs", nullptr);
  app::JobsResult out;
  out.outcome = call.outcome;
  if (const auto jobs = call.result.find("jobs"); jobs != call.result.end() && jobs->is_array()) {
    for (const auto& job : *jobs) out.jobs.push_back(ParseJob(job));
  }
  return out;
}

app::StatusResult Client::Status(const std::string& job_id) {
  Call call(*this, "status", {{"job_id", job_id}});
  app::StatusResult out;
  out.outcome = call.outcome;
  if (const auto job = call.result.find("job"); job != call.result.end()) out.job = ParseJob(*job);
  out.committed_seconds = Get(call.result, "committed_seconds", 0.0);
  return out;
}

app::RecordResult Client::Record() {
  Call call(*this, "record", {{"process", true}});
  app::RecordResult out;
  out.outcome = call.outcome;
  out.job_id = Get<std::string>(call.result, "job_id", "");
  return out;
}

app::StopResult Client::StopRecording(const std::string& job_id) {
  Call call(*this, "stop", {{"job_id", job_id}, {"stage", "record"}});
  app::StopResult out;
  out.outcome = call.outcome;
  out.state = Get<std::string>(call.result, "state", "");
  return out;
}

app::RenameResult Client::Rename(const std::string& job_id, const std::string& name) {
  Call call(*this, "rename", {{"job_id", job_id}, {"name", name}});
  app::RenameResult out;
  out.outcome = call.outcome;
  return out;
}

app::TrashResult Client::Delete(const std::string& job_id) {
  Call call(*this, "delete", {{"job_id", job_id}});
  app::TrashResult out;
  out.outcome = call.outcome;
  return out;
}

app::TrashListResult Client::Trash() {
  Call call(*this, "trash", nullptr);
  app::TrashListResult out;
  out.outcome = call.outcome;
  const auto entries = call.result.find("entries");
  if (entries == call.result.end() || !entries->is_array()) return out;
  for (const auto& item : *entries) {
    if (!item.is_object()) continue;
    app::TrashEntry entry;
    entry.trash_id = Get<std::string>(item, "trash_id", "");
    entry.job_id = Get<std::string>(item, "job_id", "");
    const auto target = Get<std::string>(item, "target", "job");
    if (target == "transcript") entry.target = app::DeleteTarget::kTranscript;
    if (target == "audio") entry.target = app::DeleteTarget::kAudio;
    entry.name = Get<std::string>(item, "name", "");
    entry.deleted_at = Get<std::string>(item, "deleted_at", "");
    entry.days_left = Get(item, "days_left", 0);
    out.entries.push_back(std::move(entry));
  }
  return out;
}

app::DevicesResult Client::Devices() {
  Call call(*this, "devices", nullptr);
  app::DevicesResult out;
  out.outcome = call.outcome;
  out.inputs = Strings(call.result, "inputs");
  return out;
}

app::RunsResult Client::Runs(const std::string& job_id) {
  Call call(*this, "runs", {{"job_id", job_id}});
  app::RunsResult out;
  out.outcome = call.outcome;
  out.job_id = Get<std::string>(call.result, "job_id", "");
  out.transcribe = ParseRuns(call.result, "transcribe");
  out.diarize = ParseRuns(call.result, "diarize");
  return out;
}

app::SetupResult Client::Init(const app::SetupRequest& request, const ProgressLine& progress) {
  app::SetupResult out;
  if (progress) {
    out.outcome = Call(*this, "subscribe_progress", {{"enabled", true}}).outcome;
    if (!out.outcome.ok()) return out;
  }
  progress_ = progress;
  Call call(*this, "init",
            {{"skip_models", request.skip_models}, {"lazy", request.lazy},
             {"verify", request.verify}, {"clip", request.clip}});
  progress_ = nullptr;
  out.outcome = call.outcome;
  out.warnings = Strings(call.result, "warnings");
  if (const auto cuda = call.result.find("cuda"); cuda != call.result.end() && cuda->is_object()) {
    out.cuda.available = Get(*cuda, "available", false);
    out.cuda.reason = Get<std::string>(*cuda, "reason", "");
  }
  const auto profile = call.result.find("profile");
  if (profile == call.result.end() || !profile->is_object()) return out;
  auto& p = out.profile;
  const auto text = [&](const char* key) { return Get<std::string>(*profile, key, ""); };
  const auto number = [&](const char* key) { return Get(*profile, key, 0); };
  p.path = text("path");
  p.os = text("os");
  p.distro = text("distro");
  p.cpu = text("cpu");
  p.cores_physical = number("cores_physical");
  p.threads_logical = number("threads_logical");
  p.ram_gb = number("ram_gb");
  p.vram_mb = number("vram_mb");
  p.avx2 = Get(*profile, "avx2", false);
  p.gpu = text("gpu");
  p.accel = text("accel");
  p.transcription_model = text("transcription_model");
  p.diarization_model = text("diarization_model");
  p.decision_source = text("decision_source");
  p.threads_batch = number("threads_batch");
  p.lang = text("lang");
  p.backend = text("backend");
  return out;
}

bool IsDefaultInstallDir(const std::filesystem::path& exe_dir,
                         const std::filesystem::path& local_app_data) {
  if (local_app_data.empty()) return false;
  std::error_code ec;
  // Compares the folders themselves, whatever the spelling; false when one does not exist.
  return std::filesystem::equivalent(exe_dir, local_app_data / "Programs" / "tinto", ec) && !ec;
}

std::filesystem::path DataDir() {
  namespace fs = std::filesystem;
  // The same order as core's tinto::paths::home().
#ifdef _WIN32
  const auto env = [](const wchar_t* name) -> fs::path {
    wchar_t* value = nullptr;
    std::size_t size = 0;
    if (_wdupenv_s(&value, &size, name) != 0 || !value) return {};
    fs::path path(value);
    free(value);
    return path;
  };
  if (auto home = env(L"TINTO_HOME"); !home.empty()) return home;
  auto user = env(L"HOME");
  if (user.empty()) user = env(L"USERPROFILE");
#else
  const auto env = [](const char* name) -> fs::path {
    const char* value = std::getenv(name);
    return value ? fs::path(value) : fs::path();
  };
  if (auto home = env("TINTO_HOME"); !home.empty()) return home;
  const auto user = env("HOME");
#endif
  return (user.empty() ? fs::current_path() : user) / ".tinto";
}

std::filesystem::path JobDir(const std::string& job_id) {
  return DataDir() / "jobs" / std::filesystem::u8path(job_id);
}

}  // namespace tinto::client

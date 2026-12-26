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
    stage.model = Get<std::string>(*it, "model", "");
    stage.backend = Get<std::string>(*it, "backend", "");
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

app::CudaCapability ParseCuda(const json& object, const char* key) {
  app::CudaCapability out;
  const auto it = object.find(key);
  if (it == object.end() || !it->is_object()) return out;
  out.available = Get(*it, "available", false);
  out.reason = Get<std::string>(*it, "reason", "");
  return out;
}

const char* TargetName(app::DeleteTarget target) {
  switch (target) {
    case app::DeleteTarget::kTranscript: return "transcript";
    case app::DeleteTarget::kAudio: return "audio";
    case app::DeleteTarget::kJob: break;
  }
  return "job";
}

app::DeleteTarget ParseTarget(const json& object) {
  const auto target = Get<std::string>(object, "target", "job");
  if (target == "transcript") return app::DeleteTarget::kTranscript;
  if (target == "audio") return app::DeleteTarget::kAudio;
  return app::DeleteTarget::kJob;
}

app::LaunchState ParseLaunch(const json& object) {
  const auto launch = Get<std::string>(object, "launch", "");
  if (launch == "started") return app::LaunchState::kStarted;
  if (launch == "starting") return app::LaunchState::kStarting;
  return app::LaunchState::kNone;
}

json RecordParams(const app::RecordRequest& request) {
  json params = json::object();
  if (request.source != app::Source::kDefault) {
    params["source"] = request.source == app::Source::kInput    ? "input"
                       : request.source == app::Source::kSystem ? "system"
                                                                : "both";
  }
  if (!request.device.empty()) params["device"] = request.device;
  if (request.foreground) params["foreground"] = true;
  if (!request.job_id.empty()) params["job_id"] = request.job_id;
  if (request.process) params["process"] = true;
  if (request.name) params["name"] = *request.name;
  return params;
}

json StageParams(const app::StageRequest& request) {
  json params = {{"job_id", request.job_id},
                 {"stage", kStageNames[static_cast<std::size_t>(request.stage)]}};
  if (request.foreground) params["foreground"] = true;
  if (request.model) params["model"] = *request.model;
  if (request.lang) params["lang"] = *request.lang;
  if (request.threads) params["threads"] = *request.threads;
  if (request.speakers) params["speakers"] = *request.speakers;
  if (request.source) params["source"] = *request.source;
  if (request.device) params["device"] = *request.device;
  if (request.pending_only) params["pending_only"] = true;
  return params;
}

app::StageResult ParseStageResult(const json& doc) {
  app::StageResult out;
  out.job_id = Get<std::string>(doc, "job_id", "");
  out.launch = ParseLaunch(doc);
  out.worker_pid = Get<std::int32_t>(doc, "worker_pid", 0);
  out.log_path = Get<std::string>(doc, "log_path", "");
  out.ran = Get(doc, "ran", false);
  out.state = Get<std::string>(doc, "state", "");
  out.run_id = Get<std::string>(doc, "run_id", "");
  out.backend = Get<std::string>(doc, "backend", "");
  out.percent = Get(doc, "percent", 0.0);
  out.recorded = Get(doc, "recorded", false);
  return out;
}

app::SetupResult ParseSetup(const json& doc) {
  app::SetupResult out;
  out.warnings = Strings(doc, "warnings");
  out.cuda = ParseCuda(doc, "cuda");
  const auto profile = doc.find("profile");
  if (profile == doc.end() || !profile->is_object()) return out;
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
  app::RecordRequest request;
  request.process = true;
  return Record(request);
}

app::RecordResult Client::Record(const app::RecordRequest& request) {
  Call call(*this, "record", RecordParams(request));
  app::RecordResult out;
  out.outcome = call.outcome;
  out.job_id = Get<std::string>(call.result, "job_id", "");
  out.launch = ParseLaunch(call.result);
  out.worker_pid = Get<std::int32_t>(call.result, "worker_pid", 0);
  out.log_path = Get<std::string>(call.result, "log_path", "");
  out.recorded = Get(call.result, "recorded", false);
  return out;
}

app::StopResult Client::StopRecording(const std::string& job_id) {
  return Stop({job_id, app::Stage::kRecord});
}

app::StageResult Client::Start(const app::StageRequest& request) {
  Call call(*this, "start", StageParams(request));
  auto out = ParseStageResult(call.result);
  out.outcome = call.outcome;
  return out;
}

app::StageResult Client::Resume(const app::StageRequest& request) {
  Call call(*this, "resume", StageParams(request));
  auto out = ParseStageResult(call.result);
  out.outcome = call.outcome;
  return out;
}

app::StopResult Client::Stop(const app::StopRequest& request) {
  Call call(*this, "stop", {{"job_id", request.job_id},
                            {"stage", kStageNames[static_cast<std::size_t>(request.stage)]}});
  app::StopResult out;
  out.outcome = call.outcome;
  out.state = Get<std::string>(call.result, "state", "");
  return out;
}

app::AlignResult Client::Align(const app::AlignRequest& request) {
  json params = {{"job_id", request.job_id}};
  if (!request.transcribe_run.empty()) params["transcribe_run"] = request.transcribe_run;
  if (!request.diarize_run.empty()) params["diarize_run"] = request.diarize_run;
  Call call(*this, "align", std::move(params));
  app::AlignResult out;
  out.outcome = call.outcome;
  out.job_id = Get<std::string>(call.result, "job_id", "");
  out.run_id = Get<std::string>(call.result, "run_id", "");
  out.aligned_path = Get<std::string>(call.result, "aligned_path", "");
  out.speakers = Get<std::uint64_t>(call.result, "speakers", 0);
  out.labeled_segments = Get<std::uint64_t>(call.result, "labeled_segments", 0);
  out.changed = Get(call.result, "changed", false);
  return out;
}

app::RenameResult Client::Rename(const std::string& job_id, const std::string& name) {
  Call call(*this, "rename", {{"job_id", job_id}, {"name", name}});
  app::RenameResult out;
  out.outcome = call.outcome;
  return out;
}

namespace {

app::TrashResult ParseTrashResult(const json& doc) {
  app::TrashResult out;
  out.job_id = Get<std::string>(doc, "job_id", "");
  out.target = ParseTarget(doc);
  out.trash_id = Get<std::string>(doc, "trash_id", "");
  return out;
}

}  // namespace

app::TrashResult Client::Delete(const std::string& job_id, app::DeleteTarget target) {
  json params = {{"job_id", job_id}};
  if (target != app::DeleteTarget::kJob) params["target"] = TargetName(target);
  Call call(*this, "delete", std::move(params));
  auto out = ParseTrashResult(call.result);
  out.outcome = call.outcome;
  return out;
}

app::TrashResult Client::Restore(const app::RestoreRequest& request) {
  json params = {{"job_id", request.job_id}};
  // The whole job is the absence of a target.
  if (request.target && *request.target != app::DeleteTarget::kJob) {
    params["target"] = TargetName(*request.target);
  }
  if (request.trash_id) params["trash_id"] = *request.trash_id;
  Call call(*this, "restore", std::move(params));
  auto out = ParseTrashResult(call.result);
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
    entry.target = ParseTarget(item);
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

app::HealthResult Client::Health(const app::HealthRequest& request) {
  Call call(*this, "health", {{"detailed", request.detailed}});
  const json& doc = call.result;
  app::HealthResult out;
  out.outcome = call.outcome;
  // An incomplete setup has no message; Call made one up for it.
  if (const auto it = doc.find("outcome"); it != doc.end() && it->is_object() && !out.outcome.ok()) {
    out.outcome.message = Get<std::string>(*it, "message", "");
  }
  out.cuda = ParseCuda(doc, "cuda");
  out.ready = Get(doc, "ready", false);
  out.version = Get<std::string>(doc, "version", "");
  out.data_dir = Get<std::string>(doc, "data_dir", "");
  out.profile_path = Get<std::string>(doc, "profile_path", "");
  out.has_profile = Get(doc, "has_profile", false);
  out.os = Get<std::string>(doc, "os", "");
  out.distro = Get<std::string>(doc, "distro", "");
  out.cores_physical = Get(doc, "cores_physical", 0);
  out.ram_gb = Get(doc, "ram_gb", 0);
  out.downloader_available = Get(doc, "downloader_available", false);
  out.transcription_built_in = Get(doc, "transcription_built_in", false);
  out.diarization_built_in = Get(doc, "diarization_built_in", false);
  if (const auto assets = doc.find("assets"); assets != doc.end() && assets->is_array()) {
    for (const auto& item : *assets) {
      if (!item.is_object()) continue;
      out.assets.push_back({Get<std::string>(item, "name", ""),
                            Get<std::string>(item, "label", ""), Get(item, "shown", true)});
    }
  }
  out.models_total = Get<std::size_t>(doc, "models_total", 0);
  out.models_ready = Get<std::size_t>(doc, "models_ready", 0);
  out.models_pending = Get<std::size_t>(doc, "models_pending", 0);
  if (const auto audio = doc.find("audio"); audio != doc.end() && audio->is_object()) {
    out.audio.enumerated = Get(*audio, "enumerated", false);
    out.audio.backend = Get<std::string>(*audio, "backend", "");
    out.audio.inputs = Get(*audio, "inputs", 0u);
    out.audio.outputs = Get(*audio, "outputs", 0u);
  }
  out.worker_running = Get(doc, "worker_running", false);
  return out;
}

app::Outcome Client::Subscribe(const ProgressLine& progress) {
  if (!progress) return {};
  return Call(*this, "subscribe_progress", {{"enabled", true}}).outcome;
}

app::SetupResult Client::Init(const app::SetupRequest& request, const ProgressLine& progress) {
  if (const auto subscribed = Subscribe(progress); !subscribed.ok()) {
    app::SetupResult failed;
    failed.outcome = subscribed;
    return failed;
  }
  progress_ = progress;
  Call call(*this, "init",
            {{"skip_models", request.skip_models}, {"lazy", request.lazy},
             {"verify", request.verify}, {"clip", request.clip}});
  progress_ = nullptr;
  auto out = ParseSetup(call.result);
  out.outcome = call.outcome;
  return out;
}

app::SetupResult Client::Calibrate(const app::SetupRequest& request, const ProgressLine& progress) {
  if (const auto subscribed = Subscribe(progress); !subscribed.ok()) {
    app::SetupResult failed;
    failed.outcome = subscribed;
    return failed;
  }
  progress_ = progress;
  Call call(*this, "calibrate",
            {{"lazy", request.lazy}, {"verify", request.verify}, {"clip", request.clip}});
  progress_ = nullptr;
  auto out = ParseSetup(call.result);
  out.outcome = call.outcome;
  return out;
}

app::CudaSetupResult Client::SetupCuda(const app::CudaSetupRequest& request,
                                       const ProgressLine& progress) {
  app::CudaSetupResult out;
  out.outcome = Subscribe(progress);
  if (!out.outcome.ok()) return out;
  json params = {{"install", request.install}};
  if (request.expected_bytes) params["expected_bytes"] = request.expected_bytes;
  progress_ = progress;
  Call call(*this, "cuda_setup", std::move(params));
  progress_ = nullptr;
  out.outcome = call.outcome;
  out.backend = ParseCuda(call.result, "backend");
  out.installed = Get(call.result, "installed", false);
  out.compatible = Get(call.result, "compatible", false);
  out.compatibility = Get<std::string>(call.result, "compatibility", "");
  out.download_bytes = Get<std::uint64_t>(call.result, "download_bytes", 0);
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

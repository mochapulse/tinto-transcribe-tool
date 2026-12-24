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
    if (client.broken_ || !client.transport_.WriteLine(request.dump()) ||
        !client.transport_.ReadLine(line)) {
      client.broken_ = true;
      outcome = Failed("tinto did not answer");
      return;
    }
    const json reply = json::parse(line, nullptr, false);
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

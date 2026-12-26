#include "tinto/app/serialization.hpp"

#include <set>

#include "json.hpp"

namespace tinto::app {

namespace {

using json = nlohmann::json;

const char* KindName(ErrorKind kind) {
  switch (kind) {
    case ErrorKind::kNone: return "none";
    case ErrorKind::kUsage: return "usage";
    case ErrorKind::kFailed: return "failed";
  }
  return "none";
}

const char* LaunchName(LaunchState state) {
  switch (state) {
    case LaunchState::kNone: return "none";
    case LaunchState::kStarted: return "started";
    case LaunchState::kStarting: return "starting";
  }
  return "none";
}

json Out(const Outcome& v) {
  return {{"ok", v.ok()}, {"error_kind", KindName(v.kind)}, {"message", v.message}};
}

json Out(const StageView& v) {
  return {{"state", v.state}, {"percent", v.percent}, {"error", v.error},
          {"interrupted", v.interrupted}, {"pid", v.pid}, {"model", v.model},
          {"backend", v.backend}};
}

json Out(const JobSummary& v) {
  json stages = json::object();
  for (const Stage s : kAllStages) stages[ToString(s)] = Out(v.stage(s));
  return {{"id", v.id}, {"created", v.created}, {"valid", v.valid}, {"name", v.name},
          {"audio_deleted", v.audio_deleted}, {"auto_process", v.auto_process}, {"stages", stages}};
}

json Out(const ProfileInfo& v) {
  return {{"path", v.path}, {"os", v.os}, {"distro", v.distro}, {"cpu", v.cpu},
          {"cores_physical", v.cores_physical}, {"threads_logical", v.threads_logical},
          {"ram_gb", v.ram_gb}, {"vram_mb", v.vram_mb}, {"avx2", v.avx2}, {"gpu", v.gpu},
          {"accel", v.accel}, {"transcription_model", v.transcription_model},
          {"diarization_model", v.diarization_model}, {"decision_source", v.decision_source},
          {"threads_batch", v.threads_batch}, {"lang", v.lang}, {"backend", v.backend}};
}

json Out(const std::vector<RunInfo>& runs) {
  json out = json::array();
  for (const auto& r : runs) {
    out.push_back({{"run_id", r.run_id}, {"model", r.model}, {"state", r.state},
                   {"started", r.started}, {"finished", r.finished}, {"latest", r.latest},
                   {"speakers", r.speakers}, {"path", r.path}});
  }
  return out;
}

std::string Dump(json value) {
  value["schema_version"] = kSchemaVersion;
  return value.dump();
}

// ---- request parsing --------------------------------------------------------------

class Reader {
 public:
  Reader(const std::string& text, std::set<std::string> known, std::string& error)
      : known_(std::move(known)), error_(error) {
    doc_ = json::parse(text, nullptr, false);
    if (doc_.is_discarded() || !doc_.is_object()) {
      Fail("the request is not a JSON object");
      return;
    }
    for (const auto& item : doc_.items()) {
      if (item.key() != "schema_version" && !known_.count(item.key())) {
        Fail("unknown field '" + item.key() + "'");
        return;
      }
    }
  }
  bool ok() const { return ok_; }

  void Str(const char* key, std::string& out) {
    if (!Has(key)) return;
    if (!doc_[key].is_string()) return Wrong(key, "a string");
    out = doc_[key].get<std::string>();
  }
  void OptStr(const char* key, std::optional<std::string>& out) {
    if (!Has(key)) return;
    if (!doc_[key].is_string()) return Wrong(key, "a string");
    out = doc_[key].get<std::string>();
  }
  void Bool(const char* key, bool& out) {
    if (!Has(key)) return;
    if (!doc_[key].is_boolean()) return Wrong(key, "a boolean");
    out = doc_[key].get<bool>();
  }
  void OptInt(const char* key, std::optional<int>& out) {
    if (!Has(key)) return;
    if (!doc_[key].is_number_integer()) return Wrong(key, "an integer");
    out = doc_[key].get<int>();
  }
  void Bytes(const char* key, std::uint64_t& out) {
    if (!Has(key)) return;
    if (!doc_[key].is_number_unsigned()) return Wrong(key, "a non-negative integer");
    out = doc_[key].get<std::uint64_t>();
  }
  template <typename E, typename Parse>
  void Enum(const char* key, E& out, Parse parse, const char* what) {
    if (!Has(key)) return;
    if (!doc_[key].is_string()) return Wrong(key, "a string");
    const auto value = parse(doc_[key].get<std::string>());
    if (!value) return Wrong(key, what);
    out = *value;
  }

 private:
  bool Has(const char* key) { return ok_ && doc_.contains(key) && !doc_[key].is_null(); }
  void Wrong(const char* key, const char* expected) {
    Fail(std::string("field '") + key + "' must be " + expected);
  }
  void Fail(const std::string& message) {
    if (ok_) error_ = message;
    ok_ = false;
  }

  json doc_;
  std::set<std::string> known_;
  std::string& error_;
  bool ok_ = true;
};

}  // namespace

std::string ToJson(const Outcome& v) { return Dump(Out(v)); }

std::string ToJson(const JobsResult& v) {
  json jobs = json::array();
  for (const auto& job : v.jobs) jobs.push_back(Out(job));
  return Dump({{"outcome", Out(v.outcome)}, {"jobs", jobs}});
}

std::string ToJson(const StatusResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"job", Out(v.job)},
               {"committed_frames", v.committed_frames},
               {"committed_seconds", v.committed_seconds}});
}

std::string ToJson(const RecordResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"job_id", v.job_id}, {"launch", LaunchName(v.launch)},
               {"worker_pid", v.worker_pid}, {"log_path", v.log_path}, {"recorded", v.recorded}});
}

std::string ToJson(const RenameResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"job_id", v.job_id}, {"name", v.name}});
}

std::string ToJson(const TrashResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"job_id", v.job_id}, {"target", ToString(v.target)},
               {"trash_id", v.trash_id}});
}

std::string ToJson(const StageResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"job_id", v.job_id}, {"launch", LaunchName(v.launch)},
               {"worker_pid", v.worker_pid}, {"log_path", v.log_path}, {"ran", v.ran},
               {"state", v.state}, {"run_id", v.run_id}, {"percent", v.percent},
               {"backend", v.backend},
               {"recorded", v.recorded}});
}

std::string ToJson(const StopResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"state", v.state}});
}

std::string ToJson(const AlignResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"job_id", v.job_id}, {"run_id", v.run_id},
               {"aligned_path", v.aligned_path}, {"speakers", v.speakers},
               {"labeled_segments", v.labeled_segments}, {"changed", v.changed}});
}

std::string ToJson(const SetupResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"profile", Out(v.profile)}, {"cuda", {{"available", v.cuda.available}, {"reason", v.cuda.reason}}}, {"warnings", v.warnings}});
}

std::string ToJson(const CudaSetupResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"installed", v.installed}, {"compatible", v.compatible},
               {"compatibility", v.compatibility}, {"download_bytes", v.download_bytes},
               {"backend", {{"available", v.backend.available}, {"reason", v.backend.reason}}}});
}

std::string ToJson(const HealthResult& v) {
  json assets = json::array();
  for (const auto& a : v.assets) {
    assets.push_back({{"name", a.name}, {"label", a.label}, {"shown", a.shown}});
  }
  return Dump({{"outcome", Out(v.outcome)}, {"cuda", {{"available", v.cuda.available}, {"reason", v.cuda.reason}}}, {"ready", v.ready}, {"version", v.version},
               {"data_dir", v.data_dir}, {"profile_path", v.profile_path},
               {"has_profile", v.has_profile}, {"os", v.os}, {"distro", v.distro},
               {"cores_physical", v.cores_physical}, {"ram_gb", v.ram_gb},
               {"downloader_available", v.downloader_available},
               {"transcription_built_in", v.transcription_built_in},
               {"diarization_built_in", v.diarization_built_in}, {"assets", assets},
               {"models_total", v.models_total}, {"models_ready", v.models_ready},
               {"models_pending", v.models_pending},
               {"audio", {{"enumerated", v.audio.enumerated}, {"backend", v.audio.backend},
                          {"inputs", v.audio.inputs}, {"outputs", v.audio.outputs}}},
               {"worker_running", v.worker_running}});
}

std::string ToJson(const TrashListResult& v) {
  json entries = json::array();
  for (const auto& e : v.entries) {
    entries.push_back({{"trash_id", e.trash_id}, {"job_id", e.job_id},
                       {"target", ToString(e.target)}, {"name", e.name},
                       {"deleted_at", e.deleted_at}, {"days_left", e.days_left}});
  }
  return Dump({{"outcome", Out(v.outcome)}, {"entries", entries}});
}

std::string ToJson(const RunsResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"job_id", v.job_id},
               {"transcribe", Out(v.transcribe)}, {"diarize", Out(v.diarize)}});
}

std::string ToJson(const DevicesResult& v) {
  return Dump({{"outcome", Out(v.outcome)}, {"inputs", v.inputs}});
}

std::string ToJson(const RunsRequest& v) { return Dump({{"job_id", v.job_id}}); }

std::string ToJson(const StatusRequest& v) { return Dump({{"job_id", v.job_id}}); }

std::string ToJson(const RecordRequest& v) {
  json doc = {{"source", ToString(v.source)}, {"device", v.device},
              {"foreground", v.foreground}, {"job_id", v.job_id}, {"process", v.process}};
  if (v.name) doc["name"] = *v.name;
  return Dump(doc);
}

std::string ToJson(const RenameRequest& v) {
  return Dump({{"job_id", v.job_id}, {"name", v.name}});
}

std::string ToJson(const DeleteRequest& v) {
  json doc = {{"job_id", v.job_id}};
  if (v.target != DeleteTarget::kJob) doc["target"] = ToString(v.target);
  return Dump(doc);
}

std::string ToJson(const RestoreRequest& v) {
  json doc = {{"job_id", v.job_id}};
  if (v.target) doc["target"] = ToString(*v.target);
  if (v.trash_id) doc["trash_id"] = *v.trash_id;
  return Dump(doc);
}

std::string ToJson(const StageRequest& v) {
  json doc = {{"job_id", v.job_id}, {"stage", ToString(v.stage)}, {"foreground", v.foreground}};
  if (v.model) doc["model"] = *v.model;
  if (v.lang) doc["lang"] = *v.lang;
  if (v.threads) doc["threads"] = *v.threads;
  if (v.speakers) doc["speakers"] = *v.speakers;
  if (v.source) doc["source"] = *v.source;
  if (v.device) doc["device"] = *v.device;
  if (v.pending_only) doc["pending_only"] = true;
  return Dump(doc);
}

std::string ToJson(const StopRequest& v) {
  return Dump({{"job_id", v.job_id}, {"stage", ToString(v.stage)}});
}

std::string ToJson(const AlignRequest& v) {
  return Dump({{"job_id", v.job_id}, {"transcribe_run", v.transcribe_run},
               {"diarize_run", v.diarize_run}});
}

std::string ToJson(const SetupRequest& v) {
  return Dump({{"calibrate_only", v.calibrate_only}, {"skip_models", v.skip_models},
               {"lazy", v.lazy}, {"verify", v.verify}, {"clip", v.clip}});
}

std::string ToJson(const HealthRequest& v) { return Dump({{"detailed", v.detailed}}); }

bool FromJson(const std::string& text, StatusRequest& out, std::string& error) {
  Reader r(text, {"job_id"}, error);
  r.Str("job_id", out.job_id);
  return r.ok();
}

bool FromJson(const std::string& text, RunsRequest& out, std::string& error) {
  Reader r(text, {"job_id"}, error);
  r.Str("job_id", out.job_id);
  return r.ok();
}

bool FromJson(const std::string& text, RecordRequest& out, std::string& error) {
  Reader r(text, {"source", "device", "foreground", "job_id", "process", "name"}, error);
  r.OptStr("name", out.name);
  r.Bool("process", out.process);
  r.Enum("source", out.source, ParseSource, "input, system or both");
  r.Str("device", out.device);
  r.Bool("foreground", out.foreground);
  r.Str("job_id", out.job_id);
  return r.ok();
}

bool FromJson(const std::string& text, RenameRequest& out, std::string& error) {
  Reader r(text, {"job_id", "name"}, error);
  r.Str("job_id", out.job_id);
  r.Str("name", out.name);
  return r.ok();
}

bool FromJson(const std::string& text, DeleteRequest& out, std::string& error) {
  Reader r(text, {"job_id", "target"}, error);
  r.Str("job_id", out.job_id);
  r.Enum("target", out.target, ParseDeleteTarget, "transcript or audio");
  return r.ok();
}

bool FromJson(const std::string& text, RestoreRequest& out, std::string& error) {
  Reader r(text, {"job_id", "target", "trash_id"}, error);
  r.OptStr("trash_id", out.trash_id);
  r.Str("job_id", out.job_id);
  // Unlike delete, no target means "the newest deletion", so the whole job has to be named.
  const auto parse = [](const std::string& text) -> std::optional<DeleteTarget> {
    if (text == "job") return DeleteTarget::kJob;
    return ParseDeleteTarget(text);
  };
  r.Enum("target", out.target, parse, "job, transcript or audio");
  return r.ok();
}

bool FromJson(const std::string& text, StageRequest& out, std::string& error) {
  Reader r(text, {"job_id", "stage", "foreground", "model", "lang", "threads", "speakers",
                  "source", "device", "pending_only"}, error);
  r.Bool("pending_only", out.pending_only);
  r.Str("job_id", out.job_id);
  r.Enum("stage", out.stage, ParseStage, "record, transcribe or diarize");
  r.Bool("foreground", out.foreground);
  r.OptStr("model", out.model);
  r.OptStr("lang", out.lang);
  r.OptInt("threads", out.threads);
  r.OptInt("speakers", out.speakers);
  r.OptStr("source", out.source);
  r.OptStr("device", out.device);
  return r.ok();
}

bool FromJson(const std::string& text, StopRequest& out, std::string& error) {
  Reader r(text, {"job_id", "stage"}, error);
  r.Str("job_id", out.job_id);
  r.Enum("stage", out.stage, ParseStage, "record, transcribe or diarize");
  return r.ok();
}

bool FromJson(const std::string& text, AlignRequest& out, std::string& error) {
  Reader r(text, {"job_id", "transcribe_run", "diarize_run"}, error);
  r.Str("job_id", out.job_id);
  r.Str("transcribe_run", out.transcribe_run);
  r.Str("diarize_run", out.diarize_run);
  return r.ok();
}

bool FromJson(const std::string& text, SetupRequest& out, std::string& error) {
  Reader r(text, {"calibrate_only", "skip_models", "lazy", "verify", "clip"}, error);
  r.Bool("calibrate_only", out.calibrate_only);
  r.Bool("skip_models", out.skip_models);
  r.Bool("lazy", out.lazy);
  r.Bool("verify", out.verify);
  r.Str("clip", out.clip);
  return r.ok();
}

bool FromJson(const std::string& text, CudaSetupRequest& out, std::string& error) {
  Reader r(text, {"install", "expected_bytes"}, error);
  r.Bool("install", out.install);
  r.Bytes("expected_bytes", out.expected_bytes);
  return r.ok();
}

bool FromJson(const std::string& text, HealthRequest& out, std::string& error) {
  Reader r(text, {"detailed"}, error);
  r.Bool("detailed", out.detailed);
  return r.ok();
}

}  // namespace tinto::app

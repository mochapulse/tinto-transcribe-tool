#include "tinto/app/serve.hpp"

#include <exception>
#include <functional>
#include <initializer_list>
#include <istream>
#include <map>
#include <ostream>
#include <streambuf>
#include <string>

#include "json.hpp"
#include "tinto/app/serialization.hpp"

namespace tinto::app {

namespace {

using json = nlohmann::json;

// A failed request: the JSON-RPC code, the stable name clients can switch on, a message.
struct RpcError {
  int code;
  std::string name;
  std::string message;
  json data = nullptr;
};

const char* NameOf(int code) {
  switch (code) {
    case kErrParse: return "parse_error";
    case kErrInvalidRequest: return "invalid_request";
    case kErrMethodNotFound: return "method_not_found";
    case kErrInvalidParams: return "invalid_params";
    case kErrVersionMismatch: return "version_mismatch";
    default: return "internal_error";
  }
}

RpcError Error(int code, std::string message, json data = nullptr) {
  return {code, NameOf(code), std::move(message), std::move(data)};
}

// A result is the same JSON the CLI prints with --json.
json Parsed(const std::string& text) { return json::parse(text); }

template <typename Request>
Request ParseParams(const json& params, const char* method,
                    const std::function<void(Request&)>& adjust = {}) {
  Request request;
  std::string error;
  if (!params.is_null() && !params.is_object()) {
    throw Error(kErrInvalidParams, std::string(method) + ": params must be an object");
  }
  const std::string text = params.is_null() ? "{}" : params.dump();
  if (!FromJson(text, request, error)) {
    throw Error(kErrInvalidParams, std::string(method) + ": " + error);
  }
  if (adjust) adjust(request);
  return request;
}

// Fields the CLI requires as arguments are required params here too.
void Require(const json& params, const char* method, std::initializer_list<const char*> fields) {
  for (const char* field : fields) {
    if (!params.is_object() || !params.contains(field) || params[field].is_null() ||
        (params[field].is_string() && params[field].get<std::string>().empty())) {
      throw Error(kErrInvalidParams, std::string(method) + ": missing param '" + field + "'");
    }
  }
}

void RejectForeground(bool foreground, const char* method) {
  if (foreground) {
    throw Error(kErrInvalidParams,
                std::string(method) + ": 'foreground' is not supported by serve; stages run in "
                                      "detached workers, poll 'status' for progress");
  }
}

json ProtocolVersion(const json& params) {
  if (!params.is_null() && !params.is_object()) {
    throw Error(kErrInvalidParams, "protocol_version: params must be an object");
  }
  const std::string server = Version();
  if (params.is_object()) {
    for (const auto& item : params.items()) {
      if (item.key() != "version" && item.key() != "schema_version") {
        throw Error(kErrInvalidParams, "protocol_version: unknown field '" + item.key() + "'");
      }
    }
    const bool wrong_version =
        params.contains("version") && (!params["version"].is_string() ||
                                       params["version"].get<std::string>() != server);
    const bool wrong_schema =
        params.contains("schema_version") && (!params["schema_version"].is_number_integer() ||
                                              params["schema_version"].get<int>() != kSchemaVersion);
    if (wrong_version || wrong_schema) {
      throw Error(kErrVersionMismatch,
                  "this client was built for another tinto version (server: tinto " + server +
                      ", schema " + std::to_string(kSchemaVersion) +
                      "); there is no compatibility layer, install the matching version",
                  {{"version", server}, {"schema_version", kSchemaVersion}});
    }
  }
  return {{"version", server}, {"schema_version", kSchemaVersion}};
}

void RejectParams(const json& params, const char* method) {
  if (!(params.is_null() || (params.is_object() && params.empty()))) {
    throw Error(kErrInvalidParams, std::string(method) + ": takes no params");
  }
}

// Sends each complete line written to it as a `progress` notification of one request.
class ProgressBuffer : public std::streambuf {
 public:
  ProgressBuffer(std::ostream& out, json id) : out_(out), id_(std::move(id)) {}
  ~ProgressBuffer() override { Send(); }

 protected:
  int overflow(int c) override {
    if (c == traits_type::eof()) return 0;
    if (c == '\n') Send();
    else line_.push_back(static_cast<char>(c));
    return c;
  }

 private:
  void Send() {
    if (line_.empty()) return;
    const json note = {{"jsonrpc", "2.0"}, {"method", "progress"},
                       {"params", {{"id", id_}, {"line", line_}}}};
    out_ << note.dump(-1, ' ', false, json::error_handler_t::replace) << '\n' << std::flush;
    line_.clear();
  }

  std::ostream& out_;
  const json id_;
  std::string line_;
};

// What lasts as long as the connection.
struct Session {
  bool progress = false;  // `subscribe_progress`
};

json SubscribeProgress(const json& params, Session& session) {
  if (!params.is_object() || params.size() != 1 || !params.contains("enabled") ||
      !params["enabled"].is_boolean()) {
    throw Error(kErrInvalidParams, "subscribe_progress: takes a boolean 'enabled'");
  }
  session.progress = params["enabled"].get<bool>();
  return {{"enabled", session.progress}, {"schema_version", kSchemaVersion}};
}

json Dispatch(App& app, const std::string& method, const json& params, const Progress& progress) {
  // A server can live for weeks: every request purges, as every command does.
  app.PurgeTrash();
  if (method == "protocol_version") return ProtocolVersion(params);
  if (method == "jobs") {
    RejectParams(params, "jobs");
    return Parsed(ToJson(app.ListJobs()));
  }
  if (method == "trash") {
    RejectParams(params, "trash");
    return Parsed(ToJson(app.ListTrash()));
  }
  if (method == "devices") {
    RejectParams(params, "devices");
    return Parsed(ToJson(app.Devices()));
  }
  if (method == "runs") {
    Require(params, "runs", {"job_id"});
    return Parsed(ToJson(app.Runs(ParseParams<RunsRequest>(params, "runs"))));
  }
  if (method == "status") {
    Require(params, "status", {"job_id"});
    return Parsed(ToJson(app.Status(ParseParams<StatusRequest>(params, "status"))));
  }
  if (method == "rename") {
    Require(params, "rename", {"job_id"});
    // An empty name is the use case's usage error, as on the command line.
    if (!params.contains("name") || params["name"].is_null()) {
      throw Error(kErrInvalidParams, "rename: missing param 'name'");
    }
    return Parsed(ToJson(app.Rename(ParseParams<RenameRequest>(params, "rename"))));
  }
  if (method == "delete") {
    Require(params, "delete", {"job_id"});
    return Parsed(ToJson(app.Delete(ParseParams<DeleteRequest>(params, "delete"))));
  }
  if (method == "restore") {
    Require(params, "restore", {"job_id"});
    return Parsed(ToJson(app.Restore(ParseParams<RestoreRequest>(params, "restore"))));
  }
  if (method == "start" || method == "resume") {
    Require(params, method.c_str(), {"job_id", "stage"});
    const auto request = ParseParams<StageRequest>(params, method.c_str());
    RejectForeground(request.foreground, method.c_str());
    return Parsed(ToJson(method == "start" ? app.StartStage(request) : app.ResumeStage(request)));
  }
  if (method == "stop") {
    Require(params, "stop", {"job_id", "stage"});
    return Parsed(ToJson(app.StopStage(ParseParams<StopRequest>(params, "stop"))));
  }
  if (method == "align") {
    Require(params, "align", {"job_id"});
    return Parsed(ToJson(app.Align(ParseParams<AlignRequest>(params, "align"))));
  }
  if (method == "record") {
    const auto request = ParseParams<RecordRequest>(params, "record");
    RejectForeground(request.foreground, "record");
    return Parsed(ToJson(app.Record(request)));
  }
  if (method == "calibrate") {
    const auto request = ParseParams<SetupRequest>(params, "calibrate", [](SetupRequest& r) {
      r.calibrate_only = true;
      r.skip_models = false;
    });
    return Parsed(ToJson(app.Setup(request, progress)));
  }
  if (method == "init") {
    const auto request = ParseParams<SetupRequest>(params, "init", [](SetupRequest& r) {
      r.calibrate_only = false;
    });
    return Parsed(ToJson(app.Init(request, progress)));
  }
  if (method == "cuda_setup") {
    return Parsed(
        ToJson(app.SetupCuda(ParseParams<CudaSetupRequest>(params, "cuda_setup"), progress)));
  }
  if (method == "health") {
    return Parsed(ToJson(app.Health(ParseParams<HealthRequest>(params, "health"))));
  }
  throw Error(kErrMethodNotFound, "unknown method '" + method + "'");
}

json ErrorResponse(const json& id, const RpcError& error) {
  json body = {{"code", error.code}, {"message", error.message}};
  json data = error.data.is_object() ? error.data : json::object();
  data["name"] = error.name;
  body["data"] = data;
  return {{"jsonrpc", "2.0"}, {"id", id}, {"error", body}};
}

// Cheap pre-scan of the bracket depth outside strings, so a hostile line is refused before the
// recursive parser, copy and destructor of nlohmann::json can overflow the stack.
bool TooDeep(const std::string& line) {
  std::size_t depth = 0;
  bool in_string = false;
  for (std::size_t i = 0; i < line.size(); ++i) {
    const char c = line[i];
    if (in_string) {
      if (c == '\\') ++i;
      else if (c == '"') in_string = false;
    } else if (c == '"') {
      in_string = true;
    } else if (c == '[' || c == '{') {
      if (++depth > kMaxNestingDepth) return true;
    } else if ((c == ']' || c == '}') && depth > 0) {
      --depth;
    }
  }
  return false;
}

// Handles one request line. Returns false when no response is due (a notification).
bool Handle(App& app, Session& session, std::ostream& out, const std::string& line,
            json& response) {
  if (TooDeep(line)) {
    response = ErrorResponse(nullptr, Error(kErrInvalidRequest,
        "the request nests arrays or objects deeper than " + std::to_string(kMaxNestingDepth)));
    return true;
  }
  const json request = json::parse(line, nullptr, false);
  if (request.is_discarded()) {
    response = ErrorResponse(nullptr, Error(kErrParse, "the line is not valid JSON"));
    return true;
  }
  if (!request.is_object()) {
    response = ErrorResponse(nullptr, Error(kErrInvalidRequest,
                                            "a request must be a JSON object (batches are not supported)"));
    return true;
  }
  const bool has_id = request.contains("id");
  json id = has_id ? request["id"] : json(nullptr);
  if (has_id && !(id.is_string() || id.is_number() || id.is_null())) {
    response = ErrorResponse(nullptr, Error(kErrInvalidRequest, "'id' must be a string, a number or null"));
    return true;
  }
  try {
    if (!request.contains("jsonrpc") || request["jsonrpc"] != "2.0" ||
        !request.contains("method") || !request["method"].is_string()) {
      throw Error(kErrInvalidRequest, "a request needs \"jsonrpc\": \"2.0\" and a string \"method\"");
    }
    const json params = request.contains("params") ? request["params"] : json(nullptr);
    const std::string method = request["method"].get<std::string>();
    json result;
    if (method == "subscribe_progress") {
      result = SubscribeProgress(params, session);
    } else {
      // A notification has no id for its progress to name.
      ProgressBuffer buffer(out, id);
      std::ostream log(&buffer);
      Progress progress;
      if (session.progress && has_id) {
        progress.log = &log;
        progress.warning = [&log](const std::string& warning) { log << warning << std::endl; };
      }
      result = Dispatch(app, method, params, progress);
    }
    if (!has_id) return false;
    response = {{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
    return true;
  } catch (const RpcError& error) {
    if (!has_id && error.code != kErrInvalidRequest) return false;
    response = ErrorResponse(id, error);
    return true;
  } catch (const std::exception& error) {
    if (!has_id) return false;
    response = ErrorResponse(id, Error(kErrInternal, error.what()));
    return true;
  }
}

}  // namespace

namespace {

// Reads one line into `line` (without the newline). A line longer than kMaxLineBytes is consumed
// to its end without being stored and reported through `too_long`. Returns false at end of input.
bool ReadLine(std::istream& in, std::string& line, bool& too_long) {
  line.clear();
  too_long = false;
  bool any = false;
  char c;
  while (in.get(c)) {
    any = true;
    if (c == '\n') return true;
    if (too_long) continue;
    if (line.size() >= kMaxLineBytes) {
      too_long = true;
      line.clear();
      line.shrink_to_fit();
      continue;
    }
    line.push_back(c);
  }
  return any;
}

}  // namespace

int Serve(App& app, std::istream& in, std::ostream& out) {
  std::string line;
  bool too_long = false;
  Session session;
  while (ReadLine(in, line, too_long)) {
    json response;
    bool respond = true;
    if (too_long) {
      response = ErrorResponse(nullptr, Error(kErrInvalidRequest,
          "the request line is longer than " + std::to_string(kMaxLineBytes) + " bytes"));
    } else {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.find_first_not_of(" \t") == std::string::npos) continue;
      respond = Handle(app, session, out, line, response);
    }
    if (respond) {
      out << response.dump(-1, ' ', false, json::error_handler_t::replace) << '\n' << std::flush;
    }
  }
  return 0;
}

}  // namespace tinto::app

// `tinto delete` and `tinto restore`: argument parsing and text output.
#include <iostream>
#include <optional>

#include "cli.hpp"
#include "tinto/app/serialization.hpp"

namespace tinto::cli {

namespace {

// <id> [transcript|audio]
bool ParseTrashArgs(const char* command, const std::vector<std::string>& args, std::string& job_id,
                    std::optional<tinto::app::DeleteTarget>& target) {
  std::string error;
  if (args.empty()) {
    error = "missing job ID";
  } else if (args.size() > 2) {
    error = "unexpected argument: " + args[2];
  } else if (!args[0].empty() && args[0][0] == '-') {
    error = "unknown option: " + args[0];
  } else if (args.size() == 2) {
    target = tinto::app::ParseDeleteTarget(args[1]);
    if (!target) error = "unknown target: " + args[1] + " (expected transcript or audio)";
  }
  if (error.empty()) {
    job_id = args[0];
    return true;
  }
  std::cerr << command << ": " << error << "\n";
  return false;
}

std::string Subject(const tinto::app::TrashResult& result) {
  switch (result.target) {
    case tinto::app::DeleteTarget::kJob: return "job " + result.job_id;
    case tinto::app::DeleteTarget::kTranscript: return "transcript of job " + result.job_id;
    case tinto::app::DeleteTarget::kAudio: return "audio of job " + result.job_id;
  }
  return result.job_id;
}

}  // namespace

int Delete(tinto::app::App& app, const std::vector<std::string>& args, bool json) {
  tinto::app::DeleteRequest request;
  std::optional<tinto::app::DeleteTarget> target;
  if (!ParseTrashArgs("delete", args, request.job_id, target)) return 2;
  if (target) request.target = *target;
  const auto result = app.Delete(request);
  if (json) {
    std::cout << tinto::app::ToJson(result) << "\n";
    return Finish(result.outcome);
  }
  if (!result.outcome.ok()) return Finish(result.outcome);
  if (result.trash_id.empty()) {
    std::cout << "delete: " << Subject(result) << " had no files; its stage was reset\n";
    return 0;
  }
  std::cout << "delete: " << Subject(result) << " moved to the trash for 15 days; bring it back "
            << "with 'tinto restore " << result.job_id;
  if (target) std::cout << " " << tinto::app::ToString(*target);
  std::cout << "'\n";
  return 0;
}

int Restore(tinto::app::App& app, const std::vector<std::string>& args, bool json) {
  tinto::app::RestoreRequest request;
  if (!ParseTrashArgs("restore", args, request.job_id, request.target)) return 2;
  const auto result = app.Restore(request);
  if (json) {
    std::cout << tinto::app::ToJson(result) << "\n";
    return Finish(result.outcome);
  }
  if (!result.outcome.ok()) return Finish(result.outcome);
  std::cout << "restore: " << Subject(result) << " restored\n";
  return 0;
}

}  // namespace tinto::cli

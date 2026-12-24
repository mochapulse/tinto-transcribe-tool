// `tinto record`: parse capture and processing options for a new job.
#include <iostream>

#include "cli.hpp"
#include "tinto/app/serialization.hpp"

namespace tinto::cli {

namespace {

// Parse -f/--foreground, --process, --name, -s/--source and -d/--device. Returns false and sets
// `error`.
bool ParseRecordOptions(const std::vector<std::string>& args, tinto::app::RecordRequest& request,
                        std::string& error) {
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    auto next = [&](std::string& dst) -> bool {
      if (i + 1 >= args.size()) {
        error = "missing value for " + a;
        return false;
      }
      dst = args[++i];
      return true;
    };
    if (a == "-f" || a == "--foreground") {
      request.foreground = true;
    } else if (a == "--process") {
      request.process = true;
    } else if (a == "--name") {
      std::string value;
      if (!next(value)) return false;
      request.name = value;
    } else if (a == "--device" || a == "-d") {
      if (!next(request.device)) return false;
    } else if (a == "--source" || a == "-s") {
      std::string value;
      if (!next(value)) return false;
      const auto source = tinto::app::ParseSource(value);
      if (!source) {
        error = "unknown source: " + value;
        return false;
      }
      request.source = *source;
    } else if (a == "--mode" || a == "-m" || a == "--quality" || a == "-q" ||
               a == "--diarize" || a == "-D" || a == "--lang" || a == "-l" ||
               a == "--threads" || a == "-t" || a == "--out" || a == "-o") {
      error = "option " + a + " was removed; use 'tinto record --process' or start stages separately";
      return false;
    } else {
      error = "unknown option: " + a;
      return false;
    }
  }
  return true;
}

}  // namespace

int Record(tinto::app::App& app, const std::vector<std::string>& args, bool json) {
  tinto::app::RecordRequest request;
  std::string error;
  if (!ParseRecordOptions(args, request, error)) {
    std::cerr << "record: " << error << "\n";
    return 2;
  }
  tinto::app::Progress progress;
  if (!json) {
    progress.job_created = [](const std::string& id) {
      std::cout << "record: job " << id << "\n" << std::flush;
    };
  }
  const auto result = app.Record(request, progress);
  if (json) {
    std::cout << tinto::app::ToJson(result) << "\n";
    return Finish(result.outcome);
  }
  PrintLaunch("record", result.launch, result.worker_pid, result.log_path);
  if (result.recorded) std::cout << "record: shutting down\n";
  return Finish(result.outcome);
}

}  // namespace tinto::cli

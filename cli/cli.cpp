#include "cli.hpp"

#include <algorithm>
#include <iostream>

#include "help.hpp"

namespace tinto::cli {

int Finish(const tinto::app::Outcome& outcome) {
  if (outcome.ok()) return 0;
  if (!outcome.message.empty()) std::cerr << outcome.message << "\n";
  return outcome.kind == tinto::app::ErrorKind::kUsage ? 2 : 1;
}

void PrintLaunch(const std::string& label, tinto::app::LaunchState state, std::int32_t pid,
                 const std::string& log_path) {
  if (state == tinto::app::LaunchState::kStarted) {
    std::cout << label << ": worker started (PID " << pid << ")\n";
  } else if (state == tinto::app::LaunchState::kStarting) {
    std::cout << label << ": worker still starting (PID " << pid << "); see " << log_path << "\n";
  }
}

int Run(const std::vector<std::string>& args, tinto::app::App& app) {
  if (args.empty() || args[0] == "--help" || args[0] == "-h") {
    return PrintHelp(std::cout);
  }
  if (args[0] == "--version" || args[0] == "-v" || args[0] == "-V") {
    std::cout << tinto::app::Version() << "\n";
    return 0;
  }

  const std::string command = args[0];
  std::vector<std::string> rest(args.begin() + 1, args.end());
  if (std::any_of(rest.begin(), rest.end(), [](const auto& arg) {
        return arg == "-h" || arg == "--help";
      })) {
    return PrintHelp(std::cout, command);
  }
  if (command == "help" && rest.size() <= 1) {
    return rest.empty() ? PrintHelp(std::cout) : PrintHelp(std::cout, rest[0]);
  }
  if (command == "init" || command == "calibrate") {
    return Init(app, command, rest);
  } else if (command == "record") {
    return Record(app, rest);
  } else if (command == "jobs") {
    return Jobs(app, rest);
  } else if (command == "status") {
    return Status(app, rest);
  } else if (command == "start") {
    return Start(app, rest);
  } else if (command == "resume") {
    return Resume(app, rest);
  } else if (command == "stop") {
    return Stop(app, rest);
  } else if (command == "align") {
    return Align(app, rest);
  } else if (command == "health" || command == "doctor") {
    if (rest.empty()) return Diagnostics(app, command == "doctor");
  } else {
    return PrintHelp(std::cerr, command);
  }

  std::cerr << command << ": unexpected argument; see 'tinto help " << command << "'\n";
  return 2;
}

}  // namespace tinto::cli

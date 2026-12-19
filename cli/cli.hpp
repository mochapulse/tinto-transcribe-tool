#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "tinto/app/app.hpp"

// Command line front end of the application layer: parses argv, prints help and the text
// form of the results, and maps outcomes to exit codes (0 success, 1 the operation failed,
// 2 usage error). It holds no logic of its own.
namespace tinto::cli {

// `args` is argv without the program name.
int Run(const std::vector<std::string>& args, tinto::app::App& app);

// Commands, one per source file. Each returns the process exit code.
int Jobs(tinto::app::App& app, const std::vector<std::string>& args);
int Status(tinto::app::App& app, const std::vector<std::string>& args);
int Start(tinto::app::App& app, const std::vector<std::string>& args);
int Resume(tinto::app::App& app, const std::vector<std::string>& args);
int Stop(tinto::app::App& app, const std::vector<std::string>& args);
int Align(tinto::app::App& app, const std::vector<std::string>& args);
int Record(tinto::app::App& app, const std::vector<std::string>& args);
int Init(tinto::app::App& app, const std::string& command, const std::vector<std::string>& args);
int Diagnostics(tinto::app::App& app, bool detailed);

// "<label>: worker started (PID n)" for a detached worker; nothing when none was launched.
void PrintLaunch(const std::string& label, tinto::app::LaunchState state, std::int32_t pid,
                 const std::string& log_path);

// Prints the outcome's message (when it has one) to stderr and returns the exit code.
int Finish(const tinto::app::Outcome& outcome);

}  // namespace tinto::cli

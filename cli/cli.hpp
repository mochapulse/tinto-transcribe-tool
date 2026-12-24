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
// With `json` set (`--json`) a command prints the app result struct as one JSON line on stdout
// instead of its text (progress text goes to stderr); the exit code is the same.
int Jobs(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Status(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Rename(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Delete(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Restore(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Start(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Resume(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Stop(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Align(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Record(tinto::app::App& app, const std::vector<std::string>& args, bool json);
int Init(tinto::app::App& app, const std::string& command, const std::vector<std::string>& args,
         bool json);
int Diagnostics(tinto::app::App& app, bool detailed, bool json);
// `tinto serve`: JSON-RPC over stdin/stdout until stdin closes (docs/serve-protocol.md).
int Serve(tinto::app::App& app, const std::vector<std::string>& args);

// "<label>: worker started (PID n)" for a detached worker; nothing when none was launched.
void PrintLaunch(const std::string& label, tinto::app::LaunchState state, std::int32_t pid,
                 const std::string& log_path);

// Prints the outcome's message (when it has one) to stderr and returns the exit code.
int Finish(const tinto::app::Outcome& outcome);

}  // namespace tinto::cli

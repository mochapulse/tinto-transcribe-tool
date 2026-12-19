#pragma once

#include <string>
#include <vector>

// Orchestrator commands over the staged jobs. Exit codes: 0 success, 1 the
// operation failed (unknown job, stage in the wrong state, runtime error), 2 usage
// error.
int CmdJobs(const std::vector<std::string>& args);
int CmdStatus(const std::vector<std::string>& args);
int CmdStart(const std::vector<std::string>& args);
int CmdResume(const std::vector<std::string>& args);
int CmdStop(const std::vector<std::string>& args);
int CmdAlign(const std::vector<std::string>& args);

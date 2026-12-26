// `tinto update`: replacing the installed tinto with the latest release by running the published
// installer, the same one the README documents.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace tinto::app {

struct UpdatePlan {
  std::string error;              // why this copy cannot update itself; empty when it can
  std::vector<std::string> argv;  // the installer subprocess; empty with an error
  std::filesystem::path prefix;   // the installer prefix this copy was installed under
};

// `executable` is the running tinto with links resolved; `pid` is its process (Windows waits for it,
// because a running program cannot be replaced there).
UpdatePlan PlanUpdate(const std::filesystem::path& executable, unsigned long pid);

// Plans for this process and starts the installer. On Linux the installer takes this process over and
// its exit code is the command's; on Windows it continues after this returns 0. An empty result
// means it started; otherwise the text says why not.
std::string StartUpdate();

}  // namespace tinto::app

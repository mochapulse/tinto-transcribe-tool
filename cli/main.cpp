// tinto CLI entry point.
//
// Staged-job command surface (see odd/pipeline/staged-jobs):
//   tinto init | record | jobs | status | start | stop | resume | align |
//   health | doctor | serve | help

#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "cli.hpp"
#include "tinto/app/real_services.hpp"

int main(int argc, char** argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);  // paths and messages are UTF-8 (see tinto.manifest)
#endif
  std::vector<std::string> args(argv + 1, argv + argc);
  auto services = tinto::app::MakeRealServices();
  services.start_companion = tinto::app::LaunchCompanion;
  tinto::app::App app(std::move(services));
  return tinto::cli::Run(args, app);
}

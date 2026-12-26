// `tinto update`: which installer command runs for an installed executable. Nothing is started here.
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "tinto/app/update.hpp"

namespace {

int g_failures = 0;

#define CHECK(expr)                                                              \
  do {                                                                           \
    if (!(expr)) {                                                               \
      std::cerr << __FILE__ << ":" << __LINE__ << ": check failed: " #expr "\n"; \
      ++g_failures;                                                              \
    }                                                                            \
  } while (0)

using tinto::app::PlanUpdate;
namespace fs = std::filesystem;

bool Has(const std::vector<std::string>& argv, const std::string& value) {
  for (const auto& item : argv)
    if (item == value) return true;
  return false;
}

}  // namespace

int main() {
#ifdef _WIN32
  const auto plan = PlanUpdate(fs::path("C:\\Users\\a b\\Programs\\tinto\\tinto.exe"), 42);
  CHECK(plan.error.empty());
  CHECK(!plan.argv.empty() && plan.argv.front() == "powershell.exe");
  CHECK(plan.argv.back().find("Wait-Process -Id 42") != std::string::npos);
  CHECK(plan.argv.back().find("install.ps1") != std::string::npos);
  CHECK(plan.argv.back().find("a b") == std::string::npos);  // the path never enters the script
  CHECK(plan.prefix == fs::path("C:\\Users\\a b\\Programs"));
  const auto loose = PlanUpdate(fs::path("C:\\src\\build\\cli\\Release\\tinto.exe"), 42);
#else
  const auto plan = PlanUpdate(fs::path("/home/a b/.local/lib/tinto/tinto"), 42);
  CHECK(plan.error.empty());
  CHECK(!plan.argv.empty() && plan.argv.front() == "/bin/bash");
  CHECK(Has(plan.argv, "--update"));
  CHECK(Has(plan.argv, "--prefix") && plan.argv.back() == "/home/a b/.local");
  CHECK(plan.argv.size() > 2 && plan.argv[2].find("a b") == std::string::npos);
  // The system install goes through --system, which is what asks for sudo.
  const auto system = PlanUpdate(fs::path("/usr/local/lib/tinto/tinto"), 42);
  CHECK(Has(system.argv, "--system") && !Has(system.argv, "--prefix"));
  const auto loose = PlanUpdate(fs::path("/src/build/cli/tinto"), 42);
#endif
  CHECK(!loose.error.empty());
  CHECK(loose.argv.empty());
  if (g_failures != 0) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "update tests passed\n";
  return 0;
}

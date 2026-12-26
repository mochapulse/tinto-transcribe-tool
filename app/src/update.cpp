// Starting the installer that updates this copy of tinto.
#include "tinto/app/update.hpp"

#include <cerrno>
#include <cstring>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace tinto::app {

namespace {

constexpr const char* kInstallBase =
    "https://raw.githubusercontent.com/mochapulse/tinto-transcribe-tool/main/install/";
constexpr const char* kNotInstalled =
    "this tinto was not installed by the installer; update it the way it was built or installed";

}  // namespace

UpdatePlan PlanUpdate(const std::filesystem::path& executable, unsigned long pid) {
  UpdatePlan plan;
  const auto directory = executable.parent_path();
#ifdef _WIN32
  // The installer's layout is <prefix>\tinto\tinto.exe.
  if (directory.filename() != "tinto") {
    plan.error = kNotInstalled;
    return plan;
  }
  plan.prefix = directory.parent_path();
  plan.argv = {"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command",
               "Wait-Process -Id " + std::to_string(pid) + " -ErrorAction SilentlyContinue; " +
                   "irm " + kInstallBase + "install.ps1 | iex"};
#else
  (void)pid;
  // The installer's layout is <prefix>/lib/tinto/tinto.
  if (directory.filename() != "tinto" || directory.parent_path().filename() != "lib") {
    plan.error = kNotInstalled;
    return plan;
  }
  plan.prefix = directory.parent_path().parent_path();
  plan.argv = {"/bin/bash", "-c", "set -o pipefail; curl -fsSL \"$1\" | bash -s -- \"${@:2}\"",
               "tinto-update", std::string(kInstallBase) + "install.sh", "--update"};
  if (plan.prefix == "/usr/local") {
    plan.argv.push_back("--system");
  } else {
    plan.argv.push_back("--prefix");
    plan.argv.push_back(plan.prefix.string());
  }
#endif
  return plan;
}

std::string StartUpdate() {
#ifdef _WIN32
  std::wstring buffer(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  if (length == 0 || length >= buffer.size()) return "could not locate the running tinto";
  const auto plan = PlanUpdate(std::filesystem::path(buffer.substr(0, length)), GetCurrentProcessId());
  if (!plan.error.empty()) return plan.error;
  // `irm | iex` takes no arguments: the installer reads these, and the child inherits them.
  if (!SetEnvironmentVariableW(L"TINTO_UPDATE", L"1") ||
      !SetEnvironmentVariableW(L"TINTO_PREFIX", plan.prefix.c_str()))
    return "could not prepare the installer environment";
  std::wstring command;
  for (const auto& argument : plan.argv) {
    // Every argument is fixed ASCII text with no quotes (the paths travel in the environment).
    if (!command.empty()) command += L' ';
    command += L'"' + std::wstring(argument.begin(), argument.end()) + L'"';
  }
  STARTUPINFOW startup{};
  startup.cb = sizeof startup;
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup,
                      &process))
    return "could not start PowerShell (Windows error " + std::to_string(GetLastError()) + ")";
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return {};
#else
  std::error_code ec;
  const auto executable = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (ec) return "could not locate the running tinto";
  const auto plan = PlanUpdate(executable, static_cast<unsigned long>(getpid()));
  if (!plan.error.empty()) return plan.error;
  std::vector<char*> argv;
  for (const auto& argument : plan.argv) argv.push_back(const_cast<char*>(argument.c_str()));
  argv.push_back(nullptr);
  // Replacing this process leaves no tinto running, which the installer requires.
  execv(argv.front(), argv.data());
  return std::string("could not start the installer: ") + std::strerror(errno);
#endif
}

}  // namespace tinto::app

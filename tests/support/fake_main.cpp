// `tinto-fake`: the tinto command line wired to the test-support services (fake models, a
// synthetic microphone) so the CLI tests run with no device and no model files. Detached
// stage workers re-run this executable, never the shipped `tinto`. Not shipped.
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "cli.hpp"
#include "fake_services.hpp"

namespace {

std::filesystem::path SelfPath(const char* argv0) {
  std::error_code ec;
#ifdef _WIN32
  std::wstring buffer(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  if (length > 0 && length < buffer.size()) return std::filesystem::path(buffer.substr(0, length));
#else
  const auto link = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (!ec) return link;
#endif
  return std::filesystem::absolute(argv0, ec);
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
#endif
  std::vector<std::string> args(argv + 1, argv + argc);
  auto services = tinto::testsupport::MakeFakeServices();
  services.worker_executable = SelfPath(argv[0]);
  // Like the product: the companion next to this executable, if any.
  services.start_companion = tinto::app::LaunchCompanion;
  tinto::app::App app(std::move(services));
  return tinto::cli::Run(args, app);
}

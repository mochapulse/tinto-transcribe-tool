// Starting the Windows notification-area companion from a recording command.
#include "tinto/app/client.hpp"
#include "tinto/app/services.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <filesystem>
#include <iostream>
#include <string>
#endif

namespace tinto::app {

void LaunchCompanion() {
#ifdef _WIN32
  // The companion enforces the single instance itself; this only avoids a useless process.
  if (HANDLE running = OpenMutexW(SYNCHRONIZE, FALSE, tinto::client::kTrayMutex)) {
    CloseHandle(running);
    return;
  }
  std::wstring buffer(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  if (length == 0 || length >= buffer.size()) return;
  const auto directory = std::filesystem::path(buffer.substr(0, length)).parent_path();
  const auto tray = directory / "tinto-tray.exe";
  std::error_code ec;
  if (!std::filesystem::is_regular_file(tray, ec)) return;

  // No inherited handles: the companion outlives this command and must not hold its output open.
  STARTUPINFOW startup{};
  startup.cb = sizeof startup;
  startup.dwFlags = STARTF_USESTDHANDLES;
  PROCESS_INFORMATION process{};
  std::wstring command = L"\"" + tray.wstring() + L"\"";
  if (!CreateProcessW(tray.c_str(), command.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS,
                      nullptr, directory.c_str(), &startup, &process)) {
    std::cerr << "record: could not start the tray (Windows error " << GetLastError() << ")\n";
    return;
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
#endif
}

}  // namespace tinto::app

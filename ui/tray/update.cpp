#include "update.hpp"

#include <windows.h>

#include <iterator>
#include <string>

namespace tinto::tray {

bool StartUpdateWindow(const std::filesystem::path& tinto, const std::filesystem::path& tray,
                       unsigned long wait_for, bool keep_open) {
  wchar_t system[MAX_PATH];
  const UINT length = GetSystemDirectoryW(system, static_cast<UINT>(std::size(system)));
  if (length == 0 || length >= std::size(system)) return false;
  const std::wstring powershell =
      std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
  // The paths travel in the environment, so the script needs no quoting.
  if (!SetEnvironmentVariableW(L"TINTO_TRAY_UPDATE_CLI", tinto.c_str()) ||
      !SetEnvironmentVariableW(L"TINTO_TRAY_UPDATE_APP", tray.c_str())) {
    return false;
  }
  // `tinto update` returns at once and leaves the installer running: -Wait also waits for it.
  std::wstring script = L"Wait-Process -Id " + std::to_wstring(wait_for) +
                        L" -ErrorAction SilentlyContinue; "
                        L"Start-Process -FilePath $env:TINTO_TRAY_UPDATE_CLI -ArgumentList update "
                        L"-NoNewWindow -Wait; "
                        L"if (Test-Path -LiteralPath $env:TINTO_TRAY_UPDATE_APP) "
                        L"{ Start-Process -FilePath $env:TINTO_TRAY_UPDATE_APP }";
  if (keep_open) script += L"; Read-Host 'Press Enter to close this window'";
  std::wstring command =
      L"\"" + powershell + L"\" -NoProfile -ExecutionPolicy Bypass -Command \"" + script + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof startup;
  PROCESS_INFORMATION process{};
  // Outside the install folder: a current directory there would block its removal.
  if (!CreateProcessW(powershell.c_str(), command.data(), nullptr, nullptr, FALSE,
                      keep_open ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW, nullptr, system, &startup,
                      &process)) {
    return false;
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
}

}  // namespace tinto::tray

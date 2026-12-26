// The Help tab's update: a console window that runs `tinto update` once the tray is gone. The
// installer refuses to replace an installation with a running program, the tray included.
#pragma once

#include <filesystem>

namespace tinto::tray {

// Starts the window. It waits for process `wait_for` to end, runs `tinto update`, waits for the
// installer that command starts, and opens `tray` again when it exists. With `keep_open` it has
// its own console and stays until Enter is pressed, so the result can be read; without it
// nothing is shown (tests). False when PowerShell cannot be started.
bool StartUpdateWindow(const std::filesystem::path& tinto, const std::filesystem::path& tray,
                       unsigned long wait_for, bool keep_open);

}  // namespace tinto::tray

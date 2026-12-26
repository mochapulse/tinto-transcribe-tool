// What the panel shows (PanelModel), what the user is looking at (ViewState) and what a drawn
// screen offers to press (Screen). Plain data: no drawing, window or process code.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "canvas.hpp"
#include "tinto/app/job_view.hpp"

namespace tinto::tray {

enum class Theme { System, Light, Dark };
const char* ToString(Theme theme);

enum class Tab { kCapture, kJobs, kTrash, kSetup, kHealth, kHelp };
inline constexpr int kTabCount = 6;

// Columns of the waveform and the samples each one covers (3 seconds across).
inline constexpr std::size_t kWaveColumns = 100;
inline constexpr std::size_t kWaveBucket = 480;

struct PanelModel {
  Theme theme = Theme::System;
  bool high_contrast = false;
  std::string version;
  client::Phase phase = client::Phase::kNoJobs;
  std::string state;  // the phase in words, or why nothing is known yet
  std::string clock = "00:00:00";
  std::array<client::StageBar, 3> stages{};
  std::vector<client::Column> microphone;  // waveform columns, newest last
  std::vector<client::Column> system;
  bool recording = false;  // a job is capturing now
  bool has_job = false;    // the job the fields below describe
  bool job_recording = false;
  bool busy = false;  // a stage of the job runs: it cannot be deleted
  std::string job_id;
  std::string job_name;  // the name, else the local creation time
  std::string job_when;  // the local creation time
  std::string message;   // an error or a failed stage's text; empty hides the banner
};

enum class Action {
  kDismiss,  // a click outside a drop-down
  kSelectTab,  // arg: Tab
  kThemeMenu,  // opens the theme drop-down under the control
  kSetTheme,   // arg: Theme
  kCycleTheme,
  kToggleRecording,
  kRename,
  kShowJob,  // the job view of the shown job
  kShowJobs,
  kOpenFolder,
  kDelete,  // asks first
  kConfirm,  // the dialog's action was accepted
  kCancel,
  kQuit,
  kUnavailable,  // drawn disabled until the tray supports it; arg tells them apart
};

enum class Role { kButton, kTab, kMenuItem };

struct Control {
  Action action = Action::kDismiss;
  int arg = 0;
  Rect box{};
  float radius = 6;
  std::string name;  // accessible name
  bool enabled = true;
  Role role = Role::kButton;
  bool focusable = true;  // false: clickable only, hidden from keyboard and assistive technology

  // Stable across redraws, so focus and UI Automation follow the control.
  int id() const { return static_cast<int>(action) * 100000 + arg + 1; }
};

struct Screen {
  std::vector<Control> controls;  // in drawing and keyboard order
  std::string text;               // the texts that are not controls, for assistive technology
};

struct Dialog {
  bool open = false;
  std::string title;
  std::string body;
  std::string ok;
  Action action = Action::kDismiss;
  bool destructive = false;
};

struct Dropdown {
  bool open = false;
  Rect anchor{};
  float width = 0;
  std::vector<std::string> items;
  int checked = -1;
  Action action = Action::kDismiss;  // a choice is this action with the item's index as arg
};

struct ViewState {
  bool menu = false;  // the right-click menu in place of the panel
  Tab tab = Tab::kCapture;
  bool job_view = false;  // the Jobs tab shows one job
  Dialog dialog;
  Dropdown dropdown;
};

}  // namespace tinto::tray

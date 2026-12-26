// What the panel shows (PanelModel), what the user is looking at (ViewState) and what a drawn
// screen offers to press (Screen). Plain data: no drawing, window or process code.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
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

// What the name field takes, in UTF-16 units: never more characters than tinto accepts
// (kMaxJobNameLength in core; tests/tray-panel.cpp compares them).
inline constexpr int kMaxNameUnits = 120;

// A listed job.
struct JobItem {
  std::string id;
  std::string name;    // empty for a job created without one
  std::string when;    // local creation time
  std::string length;  // "HH:MM:SS" of its audio; empty when unknown
  std::array<client::StageBar, 3> stages{};
  bool recording = false;
  bool busy = false;  // a stage runs: it cannot be deleted
  bool audio_deleted = false;
  std::array<bool, 3> pending{};  // a command for the stage has no answer yet
  std::string problem;            // error text of a failed stage

  // What is shown for the job: its name, else its ID.
  const std::string& Label() const { return name.empty() ? id : name; }
};

enum class SourceChoice { kBoth, kMicrophone, kSystem };

// How the next recording is made. Kept while the tray runs, not across sessions.
struct RecordOptions {
  SourceChoice source = SourceChoice::kBoth;
  std::string device;  // an input name; empty is the default microphone
  bool process = true;  // transcribe and label speakers automatically
};

// The options of the next transcription or speaker run, as indices into the choice lists; 0 is
// automatic. Kept while the tray runs.
struct StageOptions {
  int model = 0;
  int lang = 0;
  std::array<int, 2> threads{};  // transcribe, speakers
  int speakers = 0;
};

// The long call of the Setup tab that runs now or ran last; one at a time.
enum class Task { kNone, kSetup, kCalibrate, kCudaCheck, kCudaInstall };

// The choices of the next setup or calibration. Kept while the tray runs.
struct SetupOptions {
  bool lazy = false;
  bool verify = false;
  bool skip_models = false;  // setup only
  std::string clip;          // a WAV of the user's own for calibrating; empty uses tinto's
};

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
  std::string job_name;  // the name, else the ID
  std::string job_when;  // the local creation time
  std::string message;   // an error or a failed stage's text; empty hides the banner
  std::vector<JobItem> jobs;  // newest first
  JobItem viewed;             // the job of the job view; an empty ID is none
  RecordOptions options;
  std::vector<std::string> devices;  // input names
  StageOptions stage_options;
  app::RunsResult runs;         // of the viewed job
  bool has_transcript = false;  // the viewed job has a transcript file to open
  std::string align_text;       // chosen transcription run; empty is the latest
  std::string align_who;        // chosen speaker run; empty is the latest
  std::string notice;           // what the last command did; shown in the job view and the trash
  bool trash_read = false;      // the trash was listed at least once
  std::vector<app::TrashEntry> trash;  // newest first
  std::string trash_error;             // why it cannot be listed
  std::vector<std::string> restoring;  // trash IDs of restores that have no result yet
  SetupOptions setup_options;
  Task task = Task::kNone;       // the Setup task that runs
  Task done_task = Task::kNone;  // the last one that ended
  std::vector<std::string> task_lines;
  std::string task_error;
  std::optional<app::SetupResult> setup;
  std::optional<app::CudaSetupResult> cuda;
  bool checking = false;  // health or doctor runs
  std::optional<app::HealthResult> health;
  bool health_detailed = false;
};

enum class Action {
  kDismiss,  // a click outside a drop-down
  kSelectTab,  // arg: Tab
  kThemeMenu,  // opens the theme drop-down under the control
  kSetTheme,   // arg: Theme
  kCycleTheme,
  kToggleRecording,
  kRename,  // edits the name in place
  kName,    // the name itself: a double click edits it
  kShowJob,  // the job view of a listed job; arg: index in PanelModel::jobs
  kShowCurrentJob,
  kRecordingOptions,
  kSetSource,  // arg: SourceChoice
  kDeviceMenu,
  kSetDevice,  // arg: 0 is the default microphone, then PanelModel::devices
  kToggleProcess,
  kShowJobs,
  kOpenFolder,
  kDelete,  // asks first
  kConfirm,  // the dialog's action was accepted
  kCancel,
  kQuit,
  kScrollUp,     // a page of the job or trash list
  kScrollDown,
  kStageAct,  // start, resume or run again; also stops a stage. arg: app::Stage
  kModelMenu,
  kLangMenu,
  kThreadsMenu,  // arg: app::Stage
  kSpeakersMenu,
  kTextRunMenu,
  kWhoRunMenu,
  kChoose,  // an item of the list opened by one of the menus above; arg: index
  kAlign,
  kOpenTranscript,
  kCopyId,
  kAskDelete,  // arg: app::DeleteTarget
  kRestore,    // arg: index in PanelModel::trash
  kToggleLazy,
  kToggleVerify,
  kToggleSkipModels,
  kToggleClip,  // asks for a WAV file, or forgets it
  kCalibrate,
  kRunSetup,
  kCuda,  // reports the add-on, then asks before installing it
  kCheckHealth,
  kDoctor,
  kUpdate,  // asks first
  kToggleBanner,  // shows all of a long error message, or shortens it again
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
  Rect name_field{};              // where the shown job's name is edited; empty when it cannot be
  int list_first = 0;             // the job or trash list: the first row shown, how many fit and
  int list_page = 0;              // how many there are; all 0 on other screens
  int list_total = 0;
};

struct Dialog {
  bool open = false;
  std::string title;
  std::string body;
  std::string ok;
  Action action = Action::kDismiss;
  bool destructive = false;
  app::DeleteTarget target = app::DeleteTarget::kJob;  // of a kDelete dialog
  std::uint64_t bytes = 0;                             // of a kCuda dialog
};

struct Dropdown {
  bool open = false;
  Rect anchor{};
  float width = 0;
  std::vector<std::string> items;
  int checked = -1;
  Action action = Action::kDismiss;  // a choice is this action with the item's index as arg
  int opener = 0;                    // Control id of the field that opened it, where not implied
  std::vector<std::string> values;   // what each item stands for, where the data can change
};

struct ViewState {
  bool menu = false;  // the right-click menu in place of the panel
  Tab tab = Tab::kCapture;
  bool job_view = false;  // the Jobs tab shows one job
  std::string job_id;     // the job of the job view
  int scroll = 0;         // the first row of the job or trash list
  bool renaming = false;  // the window's edit control is over Screen::name_field
  bool banner_open = false;  // a long error message is shown in full, over the controls
  Dialog dialog;
  Dropdown dropdown;
};

}  // namespace tinto::tray

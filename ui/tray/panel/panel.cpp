// Header, tab bar, error banner and overlays.
#include "panel.hpp"

#include <algorithm>

#include "tabs.hpp"
#include "widgets.hpp"

namespace tinto::tray {

namespace {

struct TabInfo {
  Icon icon;
  const char* name;
};
constexpr TabInfo kTabs[kTabCount] = {
    {Icon::kWave, "Capture"}, {Icon::kList, "Jobs"},     {Icon::kTrash, "Trash"},
    {Icon::kGear, "Setup"},   {Icon::kHealth, "Health"}, {Icon::kHelp, "Help"},
};

void DrawHeader(Ui& ui, const PanelModel& model) {
  ui.Glyph(Icon::kMark, {16, 10, 36, 30}, 20, Tone::kText);
  ui.canvas.Text("tinto", {42, 8, 160, 32}, {14, true}, Tone::kText);
  ui.Select({262, 8, 344, 32}, "", ToString(model.theme),
            std::string("Theme: ") + ToString(model.theme), Action::kThemeMenu);
}

void DrawTabBar(Ui& ui, const ViewState& view) {
  for (int i = 0; i < kTabCount; ++i) {
    const Rect box = {8 + i * 57.4f, 38, 8 + (i + 1) * 57.4f - 2, 80};
    const bool on = i == static_cast<int>(view.tab);
    ui.Glyph(kTabs[i].icon, {box.left, 40, box.right, 62}, 15,
             on ? Tone::kAccentText : Tone::kMuted);
    ui.canvas.Text(kTabs[i].name, {box.left, 60, box.right, 78}, {10, on, Align::kCenter},
                   on ? Tone::kText : Tone::kMuted);
    if (on) ui.canvas.Fill({box.left + 14, 79, box.right - 14, 82}, 1.5f, Tone::kMark);
    ui.Add({Action::kSelectTab, i, box, 7,
            std::string(kTabs[i].name) + " tab" + (on ? ", selected" : ""), true, Role::kTab});
  }
  ui.Line(0, 82, kPanelSize.width);
}

// Ends below the lowest fixed control, the job view's Delete button.
constexpr float kShortBanner = 102;
constexpr float kTallBanner = 320;

struct Banner {
  Rect box{};         // empty without a message
  std::string shown;  // the message, cut to what the box holds
  bool cut = false;   // the short banner does not hold all of it
};

// The longest start of the message that fits `height` with an ellipsis after it.
std::string Shortened(ICanvas& canvas, const std::string& message, float height) {
  const auto start = [&](std::size_t bytes) {
    // Never in the middle of a UTF-8 character.
    while (bytes > 0 && (static_cast<unsigned char>(message[bytes]) & 0xC0) == 0x80) --bytes;
    return message.substr(0, bytes) + "\xE2\x80\xA6";
  };
  std::size_t fits = 0, over = message.size();
  while (over - fits > 1) {
    const std::size_t half = (fits + over) / 2;
    (canvas.TextHeight(start(half), 324, 11, false) <= height ? fits : over) = half;
  }
  return start(fits);
}

// As tall as the message needs, at the bottom of the panel. A long one is cut unless opened.
Banner MakeBanner(ICanvas& canvas, const std::string& message, bool open) {
  if (message.empty()) return {};
  const float needed = canvas.TextHeight(message, 324, 11, false) + 12;
  const float height = std::min(std::max(46.0f, needed), open ? kTallBanner : kShortBanner);
  return {{8, 592 - height, 352, 592},
          needed > height ? Shortened(canvas, message, height - 12) : message,
          needed > kShortBanner};
}

void DrawBanner(Ui& ui, const std::string& message, const Banner& banner, bool open) {
  if (message.empty()) return;
  const Rect box = banner.box;
  // What the banner hides cannot be pressed.
  auto& controls = ui.screen.controls;
  controls.erase(std::remove_if(controls.begin(), controls.end(),
                                [&](const Control& c) { return c.box.bottom > box.top; }),
                 controls.end());
  ui.canvas.Fill(box, 8, Tone::kSurface);
  ui.canvas.Stroke(box, 8, Tone::kError);
  if (banner.cut) {
    ui.Add({Action::kToggleBanner, 0, box, 8,
            open ? "Shorten the error message" : "Show the whole error message"});
  }
  ui.canvas.Text(banner.shown, {box.left + 10, box.top + 2, box.right - 10, box.bottom - 2},
                 {11, false, Align::kLeft, true}, Tone::kError);
  // Assistive technology reads all of it.
  if (!ui.screen.text.empty()) ui.screen.text += ". ";
  ui.screen.text += message;
}

}  // namespace

const char* ToString(Theme theme) {
  return theme == Theme::System ? "System" : theme == Theme::Light ? "Light" : "Dark";
}

bool CaptureEnabled(client::Phase phase) {
  return phase != client::Phase::kStarting && phase != client::Phase::kStopping &&
         phase != client::Phase::kTranscribing && phase != client::Phase::kDiarizing;
}

bool Stoppable(client::Phase phase) {
  return phase == client::Phase::kRecording || phase == client::Phase::kStopping ||
         phase == client::Phase::kStarting;
}

Size PanelSize(const ViewState& view) { return view.menu ? kMenuSize : kPanelSize; }

Screen DrawPanel(ICanvas& canvas, const PanelModel& model, const ViewState& view, int hover,
                 int focus) {
  Screen screen;
  // While the name is edited the keyboard is in that control: no ring peeks out around it.
  Ui ui(canvas, screen, view.renaming ? 0 : hover, view.renaming ? 0 : focus, model.high_contrast);
  const Size size = PanelSize(view);
  canvas.Fill({0, 0, size.width, size.height}, 0, Tone::kSurface);
  if (view.menu) {
    DrawMenu(ui, model);
    return screen;
  }
  DrawHeader(ui, model);
  DrawTabBar(ui, view);
  const Banner banner = MakeBanner(canvas, model.message, view.banner_open);
  if (!model.message.empty()) ui.bottom = banner.box.top - 4;
  switch (view.tab) {
    case Tab::kCapture:
      DrawCaptureTab(ui, model);
      break;
    case Tab::kJobs:
      if (view.job_view) {
        DrawJobView(ui, model);
      } else {
        DrawJobsTab(ui, model, view.scroll);
      }
      break;
    case Tab::kTrash:
      DrawTrashTab(ui, model, view.scroll);
      break;
    case Tab::kSetup:
      DrawSetupTab(ui, model);
      break;
    case Tab::kHealth:
      DrawHealthTab(ui, model);
      break;
    case Tab::kHelp:
      DrawHelpTab(ui, model);
      break;
  }
  // The ring of the native edit control that the window puts over the name.
  if (view.renaming && screen.name_field.right > screen.name_field.left) {
    canvas.Fill(screen.name_field, 6, Tone::kSurface);
    canvas.Stroke(screen.name_field, 6, Tone::kRing, 1.5f);
  }
  DrawBanner(ui, model.message, banner, view.banner_open);
  if (view.dropdown.open) ui.DrawDropdown(view.dropdown, size);
  if (view.dialog.open) ui.DrawDialog(view.dialog, size);
  return screen;
}

Dropdown ThemeDropdown(Theme theme, Rect anchor) {
  return {true, anchor, 150, {"System", "Light", "Dark"}, static_cast<int>(theme),
          Action::kSetTheme};
}

Dropdown DeviceDropdown(const std::vector<std::string>& devices, const std::string& current,
                        Rect anchor) {
  constexpr std::size_t kMostItems = 16;  // as many as the panel holds
  Dropdown list{true, anchor, anchor.right - anchor.left, {"Default microphone"}, 0,
                Action::kSetDevice};
  for (const auto& device : devices) {
    if (list.items.size() == kMostItems) break;
    if (device == current) list.checked = static_cast<int>(list.items.size());
    list.items.push_back(device);
  }
  return list;
}

app::RecordRequest MakeRecordRequest(const RecordOptions& options) {
  app::RecordRequest request;
  request.process = options.process;
  if (options.source == SourceChoice::kSystem) {
    request.source = app::Source::kSystem;
    return request;
  }
  request.device = options.device;
  if (options.source == SourceChoice::kMicrophone) {
    request.source = app::Source::kInput;
  } else if (!options.device.empty()) {
    request.source = app::Source::kBoth;  // a device alone records only that input
  }
  return request;
}

bool IsNewName(const std::string& previous, const std::string& typed) {
  return typed != previous && typed.find_first_not_of(" \t\r\n") != std::string::npos;
}

int CloseOverlay(ViewState& view) {
  // A dialog's action is that of the button that opened it; each drop-down has its own field.
  const Action field = view.dropdown.action == Action::kSetDevice ? Action::kDeviceMenu
                                                                  : Action::kThemeMenu;
  const int opener = view.dialog.open     ? Control{view.dialog.action}.id()
                     : view.dropdown.open ? (view.dropdown.opener != 0 ? view.dropdown.opener
                                                                       : Control{field}.id())
                                          : 0;
  view.dialog = {};
  view.dropdown = {};
  return opener;
}

bool CudaInstallable(const app::CudaSetupResult& report) {
  return report.compatible && !report.installed && !report.backend.available &&
         report.download_bytes > 0;
}

Dialog CudaDialog(std::uint64_t bytes) {
  Dialog dialog{true, "Install the CUDA add-on?",
                MegabytesText(bytes) +
                    " are downloaded, verified and installed so that transcription can use the "
                    "NVIDIA GPU. Quitting the tray stops the download.",
                "Download", Action::kCuda};
  dialog.bytes = bytes;
  return dialog;
}

std::string UpdateBlocker(const PanelModel& model) {
  bool working = model.recording || model.busy;
  for (const JobItem& job : model.jobs) working = working || job.recording || job.busy;
  if (working) return "Update waits until recording and processing finish.";
  if (model.task != Task::kNone) return "Update waits until setup finishes.";
  return {};
}

Dialog UpdateDialog() {
  return {true, "Update tinto?",
          "A newer release is installed if there is one. The tray closes, a window shows the "
          "progress, and the tray opens again. Jobs and settings are kept.",
          "Update", Action::kUpdate};
}

int ScrolledTo(const Screen& screen, int rows) {
  return std::max(0, std::min(screen.list_first + rows, screen.list_total - screen.list_page));
}

bool ScrollFocus(const Screen& screen, bool back, ViewState& view, int& focus) {
  const int row = back ? screen.list_first : screen.list_first + screen.list_page - 1;
  const Action item = view.tab == Tab::kTrash ? Action::kRestore : Action::kShowJob;
  if (screen.list_page == 0 || focus != Control{item, row}.id()) return false;
  const int next = row + (back ? -1 : 1);
  if (next < 0 || next >= screen.list_total) return false;
  view.scroll = ScrolledTo(screen, back ? -1 : 1);
  focus = Control{item, next}.id();
  return true;
}

int KeepFocus(const Screen& screen, int wanted) {
  int record = 0, other = 0;
  for (const Control& control : screen.controls) {
    if (!control.focusable) continue;
    if (control.id() == wanted) return wanted;
    if (!control.enabled) continue;
    if (control.action == Action::kToggleRecording) {
      record = control.id();
    } else if (other == 0) {
      other = control.id();
    }
  }
  return (wanted == 0 && record != 0) || other == 0 ? record : other;
}

int StepFocus(const Screen& screen, int from, bool back) {
  const int count = static_cast<int>(screen.controls.size());
  int at = -1;
  for (int i = 0; i < count; ++i) {
    if (screen.controls[i].focusable && screen.controls[i].id() == from) at = i;
  }
  // From a control that is not shown, both directions start at the first.
  const int step = back && at >= 0 ? -1 : 1;
  for (int n = 1; n <= count; ++n) {
    const Control& control = screen.controls[((at + step * n) % count + count) % count];
    if (control.focusable && control.enabled) return control.id();
  }
  return 0;
}

float FitScale(float monitor_scale, Size panel, float work_width, float work_height,
               float margin) {
  return std::min({monitor_scale, (work_width - margin) / panel.width,
                   (work_height - margin) / panel.height});
}

}  // namespace tinto::tray

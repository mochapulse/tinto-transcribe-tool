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
  ui.Select({262, 8, 344, 32}, ToString(model.theme),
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

void DrawBanner(Ui& ui, const std::string& message) {
  if (message.empty()) return;
  const Rect box = {8, 546, 352, 592};
  ui.canvas.Fill(box, 8, Tone::kSurface);
  ui.canvas.Stroke(box, 8, Tone::kError);
  ui.Note(message, {box.left + 10, box.top + 2, box.right - 10, box.bottom - 2},
          {11, false, Align::kLeft, true}, Tone::kError);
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
  Ui ui(canvas, screen, hover, focus, model.high_contrast);
  const Size size = PanelSize(view);
  canvas.Fill({0, 0, size.width, size.height}, 0, Tone::kSurface);
  if (view.menu) {
    DrawMenu(ui, model);
    return screen;
  }
  DrawHeader(ui, model);
  DrawTabBar(ui, view);
  switch (view.tab) {
    case Tab::kCapture:
      DrawCaptureTab(ui, model);
      break;
    case Tab::kJobs:
      if (view.job_view) {
        DrawJobView(ui, model);
      } else {
        DrawJobsTab(ui, model);
      }
      break;
    case Tab::kTrash:
      DrawTrashTab(ui, model);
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
  DrawBanner(ui, model.message);
  if (view.dropdown.open) ui.DrawDropdown(view.dropdown, size);
  if (view.dialog.open) ui.DrawDialog(view.dialog, size);
  return screen;
}

Dropdown ThemeDropdown(Theme theme, Rect anchor) {
  return {true, anchor, 150, {"System", "Light", "Dark"}, static_cast<int>(theme),
          Action::kSetTheme};
}

int CloseOverlay(ViewState& view) {
  // The dialog only deletes, and every drop-down is opened by the theme field.
  const int opener = view.dialog.open     ? Control{Action::kDelete}.id()
                     : view.dropdown.open ? Control{Action::kThemeMenu}.id()
                                          : 0;
  view.dialog = {};
  view.dropdown = {};
  return opener;
}

int KeepFocus(const Screen& screen, int wanted) {
  int record = 0, other = 0;
  for (const Control& control : screen.controls) {
    if (!control.focusable || !control.enabled) continue;
    if (control.id() == wanted) return wanted;
    if (control.action == Action::kToggleRecording) {
      record = control.id();
    } else if (other == 0) {
      other = control.id();
    }
  }
  return (wanted == 0 && record != 0) || other == 0 ? record : other;
}

float FitScale(float monitor_scale, Size panel, float work_width, float work_height,
               float margin) {
  return std::min({monitor_scale, (work_width - margin) / panel.width,
                   (work_height - margin) / panel.height});
}

}  // namespace tinto::tray

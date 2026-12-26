// The right-click menu, drawn in the tinto style.
#include "tabs.hpp"

#include "panel.hpp"

namespace tinto::tray {

void DrawMenu(Ui& ui, const PanelModel& model) {
  const float width = kMenuSize.width;
  ui.canvas.Fill({0, 0, width, 52}, 0, Tone::kCanvas);
  ui.Glyph(Icon::kMark, {14, 15, 36, 37}, 22, Tone::kText);
  ui.canvas.Text("tinto", {44, 6, 160, 28}, {14, true}, Tone::kText);
  ui.Note(model.state + "  \u00B7  " + model.clock, {44, 26, width - 12, 46}, {11}, Tone::kMuted);

  float y = 58;
  const auto item = [&](Icon icon, const std::string& label, Action action, int arg = 0,
                        bool arrow = false, bool enabled = true, bool strong = false) {
    const Rect row = {6, y, width - 6, y + 32};
    if (strong && enabled) ui.canvas.Fill(row, 8, Tone::kAccent);
    const Tone ink = !enabled ? Tone::kDisabled : strong ? Tone::kOnAccent : Tone::kText;
    ui.Glyph(icon, {14, y, 38, y + 32}, 13,
             !enabled ? Tone::kDisabled : strong ? Tone::kOnAccent : Tone::kAccentText);
    ui.canvas.Text(label, {46, y, width - 30, y + 32}, {12, strong}, ink);
    if (arrow) {
      ui.Glyph(Icon::kChevronRight, {width - 28, y, width - 12, y + 32}, 9, Tone::kMuted);
    }
    ui.Add({action, arg, row, 8, label, enabled, Role::kMenuItem});
    y += 34;
  };
  const auto rule = [&] {
    ui.Line(16, y + 2, width - 16);
    y += 7;
  };
  const auto tab = [&](Icon icon, const std::string& label, Tab target) {
    item(icon, label, Action::kSelectTab, static_cast<int>(target), true);
  };
  // A new recording is offered while the last job is processed.
  const bool enabled =
      model.phase != client::Phase::kStarting && model.phase != client::Phase::kStopping;
  item(model.recording ? Icon::kStop : Icon::kRecord,
       model.recording ? "Stop recording" : "Start recording", Action::kToggleRecording, 0, false,
       enabled, true);
  item(Icon::kSliders, "Recording options", Action::kRecordingOptions, 0, true);
  rule();
  tab(Icon::kList, "Jobs", Tab::kJobs);
  item(Icon::kDoc, "Current job", Action::kShowCurrentJob, 0, true, model.has_job);
  tab(Icon::kTrash, "Trash", Tab::kTrash);
  rule();
  tab(Icon::kGear, "Models and GPU", Tab::kSetup);
  tab(Icon::kHealth, "Health and doctor", Tab::kHealth);
  item(Icon::kTheme, std::string("Theme: ") + ToString(model.theme), Action::kCycleTheme);
  rule();
  item(Icon::kPower, "Quit tinto tray", Action::kQuit);
}

}  // namespace tinto::tray

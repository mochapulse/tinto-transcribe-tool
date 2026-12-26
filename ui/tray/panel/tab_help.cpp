#include "panel.hpp"
#include "tabs.hpp"

namespace tinto::tray {

void DrawHelpTab(Ui& ui, const PanelModel& model) {
  const float x = kLeft, w = kContentWidth;
  float y = kContentTop;
  static const char* const kRows[][2] = {
      {"Record", "Capture speech into a new job"}, {"Transcribe", "Turn audio into Markdown"},
      {"Speakers", "Label who spoke, then align"}, {"Trash", "Restore deletions for 15 days"},
      {"Calibrate", "Pick the best model for this PC"}, {"Doctor", "Verify models and devices"}};
  for (const auto& row : kRows) {
    ui.Note(row[0], {x, y, x + 100, y + 24}, {12, true}, Tone::kText);
    ui.Note(row[1], {x + 100, y, x + w, y + 24}, {11}, Tone::kMuted);
    y += 26;
  }
  ui.Line(x, y + 4, x + w);
  ui.Note("tinto " + model.version + "  \u00B7  local and private", {x, y + 10, x + w, y + 30},
          {11}, Tone::kMuted);
  const std::string blocker = UpdateBlocker(model);
  ui.Button({x, y + 36, x + w, y + 66}, "Update tinto", std::nullopt, Action::kUpdate,
            ButtonKind::kPlain, blocker.empty());
  y += 72;
  if (!blocker.empty()) {
    ui.Note(blocker, {x, y - 4, x + w, y + 12}, {11}, Tone::kMuted);
    y += 18;
  }
  ui.Button({x, y, x + w, y + 30}, "Quit tinto tray", Icon::kPower, Action::kQuit);
}

}  // namespace tinto::tray

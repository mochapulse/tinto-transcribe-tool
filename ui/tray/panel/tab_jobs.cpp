// The current job and its view. The protocol client has no job list for the tray yet.
#include "tabs.hpp"

namespace tinto::tray {

void DrawJobsTab(Ui& ui, const PanelModel& model) {
  const float x = kLeft, w = kContentWidth;
  float y = kContentTop;
  ui.Caption(x, y, w, "CURRENT JOB");
  y += 24;
  if (model.has_job) {
    y = JobCard(ui, model, y);
  } else {
    ui.Note("No jobs yet. Press record to create one.", {x, y, x + w, y + 30}, {12},
            Tone::kMuted);
    y += 36;
  }
  ui.Note("The full job list is not available in the tray yet. Run tinto jobs in a terminal.",
          {x, y + 6, x + w, y + 46}, {11, false, Align::kLeft, true}, Tone::kMuted);
}

void DrawJobView(Ui& ui, const PanelModel& model) {
  const float x = kLeft, w = kContentWidth;
  float y = kContentTop - 8;
  ui.Button({x, y, x + 90, y + 24}, "All jobs", Icon::kBack, Action::kShowJobs);
  y += 34;
  if (!model.has_job) {
    ui.Note("No jobs yet. Press record to create one.", {x, y, x + w, y + 30}, {12},
            Tone::kMuted);
    return;
  }
  const float name_width = ui.canvas.TextWidth(model.job_name, 15, true);
  const float right = x + name_width < x + w - 92 ? x + name_width : x + w - 92;
  ui.Note(model.job_name, {x, y, right, y + 22}, {15, true}, Tone::kText);
  ui.IconButton({right + 2, y, right + 24, y + 22}, Icon::kEdit, "Rename " + model.job_name,
                Action::kRename);
  ui.IconButton({x + w - 28, y, x + w, y + 26}, Icon::kFolder, "Open job folder",
                Action::kOpenFolder);
  ui.Note(model.job_when + "  \u00B7  " + model.clock, {x, y + 24, x + w, y + 40}, {11},
          Tone::kMuted);
  ui.Note(model.job_id, {x, y + 40, x + w, y + 56}, {10}, Tone::kMuted);
  y += 64;

  static const char* const kNames[] = {"Record", "Transcribe", "Speakers"};
  static constexpr Icon kIcons[] = {Icon::kWave, Icon::kDoc, Icon::kPeople};
  for (int i = 0; i < 3; ++i) {
    const client::StageBar& stage = model.stages[i];
    ui.Card({x, y, x + w, y + 44});
    ui.Glyph(kIcons[i], {x + 8, y + 6, x + 32, y + 36}, 14, Tone::kAccentText);
    ui.Note(kNames[i], {x + 40, y + 4, x + 180, y + 23}, {13, true}, Tone::kText);
    float text = x + 40;
    if (stage.failed) {
      ui.Glyph(Icon::kCross, {text, y + 23, text + 8, y + 39}, 8, Tone::kError);
      text += 14;
    }
    ui.Note(StageText(stage, i), {text, y + 22, x + w - 100, y + 40}, {11},
            stage.failed ? Tone::kError : Tone::kMuted);
    if (i == 0 && model.job_recording) {
      ui.Button({x + w - 98, y + 9, x + w - 8, y + 35}, "Stop", Icon::kStop,
                Action::kToggleRecording, ButtonKind::kPlain, CaptureEnabled(model.phase));
    }
    y += 50;
  }
  ui.Button({x, y + 4, x + w, y + 34}, "Delete\u2026", Icon::kTrash, Action::kDelete,
            ButtonKind::kPlain, !model.busy);
  ui.Note(
      "Starting and stopping stages, alignment and opening transcripts are not available in the "
      "tray yet. Use the tinto command line.",
      {x, y + 42, x + w, y + 90}, {11, false, Align::kLeft, true}, Tone::kMuted);
}

}  // namespace tinto::tray

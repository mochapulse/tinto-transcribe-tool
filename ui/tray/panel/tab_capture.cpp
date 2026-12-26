// Record or stop, the clock, the live signal, the three stages and the current job.
#include "tabs.hpp"

namespace tinto::tray {

float JobCard(Ui& ui, const PanelModel& model, float y) {
  const float x = kLeft, w = kContentWidth;
  const Rect card = {x, y, x + w, y + 44};
  ui.Card(card, 1.0f);
  ui.canvas.Fill({x, y + 10, x + 3, y + 34}, 1.5f, Tone::kMark);
  ui.canvas.Text(model.job_name, {x + 12, y + 4, x + w - 136, y + 24}, {13, true}, Tone::kText);
  ui.canvas.Text(model.job_when, {x + 12, y + 22, x + w - 90, y + 40}, {11}, Tone::kMuted);
  const StageSummary summary = JobSummaryText(model.stages);
  ui.canvas.Text(summary.text, {x + w - 134, y + 4, x + w - 26, y + 24},
                 {11, false, Align::kRight}, summary.failed ? Tone::kError : Tone::kAccentText);
  for (int i = 0; i < 3; ++i) ui.StageDot(x + w - 52 + i * 11.0f, y + 32, model.stages[i]);
  ui.Glyph(Icon::kChevronRight, {x + w - 20, y, x + w - 4, y + 44}, 9, Tone::kMuted);
  ui.Add({Action::kShowJob, 0, card, 8, "Open job " + model.job_name + ", " + summary.text});
  return y + 50;
}

void DrawCaptureTab(Ui& ui, const PanelModel& model) {
  const float x = kLeft, w = kContentWidth, y = kContentTop;
  const Rect round = {x, y, x + 56, y + 56};
  const bool enabled = CaptureEnabled(model.phase);
  const bool stop = Stoppable(model.phase);
  ui.canvas.Circle(x + 28, y + 28, 28, enabled ? Tone::kAccent : Tone::kSubtle);
  if (!enabled) ui.canvas.Circle(x + 28, y + 28, 27.5f, Tone::kBorderStrong, 1);
  ui.Glyph(stop ? Icon::kStop : Icon::kRecord, round, 20,
           enabled ? Tone::kOnAccent : Tone::kDisabled);
  ui.Add({Action::kToggleRecording, 0, round, 28, stop ? "Stop recording" : "Start recording",
          enabled});

  ui.canvas.Text(model.clock, {x + 72, y - 2, x + w, y + 34}, {27, true}, Tone::kText);
  // The state, then the job's name with its rename button.
  const std::string state = model.has_job ? model.state + "  \u00B7" : model.state;
  const float state_width = ui.canvas.TextWidth(state, 12, false);
  ui.Note(state, {x + 72, y + 36, x + w, y + 58}, {12}, Tone::kMuted);
  if (model.has_job) {
    const float left = x + 72 + state_width + 6;
    const float name_width = ui.canvas.TextWidth(model.job_name, 12, true);
    const float right = left + name_width < x + w - 22 ? left + name_width : x + w - 22;
    ui.Note(model.job_name, {left, y + 36, right, y + 58}, {12, true}, Tone::kText);
    ui.IconButton({right + 2, y + 36, right + 22, y + 58}, Icon::kEdit,
                  "Rename " + model.job_name, Action::kRename);
  }

  ui.Wave({x, y + 68, x + w, y + 102}, model);
  ui.StageBars(x, y + 114, w, model);
  ui.Line(x, y + 148, x + w);

  float next = y + 158;
  ui.Caption(x, next, w, "CURRENT JOB");
  next += 22;
  if (model.has_job) {
    next = JobCard(ui, model, next);
  } else {
    ui.Note("No jobs yet. Press record to create one.", {x, next, x + w, next + 30}, {12},
            Tone::kMuted);
    next += 36;
  }
  ui.Button({x, next + 2, x + w, next + 32}, "Open job folder", Icon::kFolder, Action::kOpenFolder,
            ButtonKind::kPlain, model.has_job);
}

}  // namespace tinto::tray

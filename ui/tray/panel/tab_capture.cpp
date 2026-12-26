// Record or stop, the clock, the live signal, the three stages, the recording options and the
// recent jobs.
#include "tabs.hpp"

namespace tinto::tray {

float JobCard(Ui& ui, const PanelModel& model, int index, float y) {
  const JobItem& job = model.jobs[static_cast<std::size_t>(index)];
  const float x = kLeft, w = kContentWidth;
  const bool current = job.id == model.job_id;
  const Rect card = {x, y, x + w, y + 44};
  ui.Card(card, current ? 1.0f : 0.55f);
  if (current) ui.canvas.Fill({x, y + 10, x + 3, y + 34}, 1.5f, Tone::kMark);
  ui.canvas.Text(job.Label(), {x + 12, y + 4, x + w - 136, y + 24}, {13, true}, Tone::kText);
  const std::string when = job.length.empty() ? job.when : job.when + "  \u00B7  " + job.length;
  ui.canvas.Text(when, {x + 12, y + 22, x + w - 90, y + 40}, {11}, Tone::kMuted);
  const StageSummary summary = JobSummaryText(job.stages);
  ui.canvas.Text(summary.text, {x + w - 134, y + 4, x + w - 26, y + 24},
                 {11, false, Align::kRight}, summary.failed ? Tone::kError : Tone::kAccentText);
  for (int i = 0; i < 3; ++i) ui.StageDot(x + w - 52 + i * 11.0f, y + 32, job.stages[i]);
  ui.Glyph(Icon::kChevronRight, {x + w - 20, y, x + w - 4, y + 44}, 9, Tone::kMuted);
  std::string name = "Open job " + job.Label() + ", " + job.when;
  if (!job.length.empty()) name += ", " + job.length;
  ui.Add({Action::kShowJob, index, card, 8, name + ", " + summary.text});
  return y + 50;
}

void JobName(Ui& ui, const std::string& name, float left, float top, float limit, int size) {
  const float width = ui.canvas.TextWidth(name, size, true);
  const float right = left + width < limit - 24 ? left + width : limit - 24;
  ui.Note(name, {left, top, right, top + 22}, {size, true}, Tone::kText);
  Control text{Action::kName, 0, {left, top, right, top + 22}, 4, "Job name"};
  text.focusable = false;
  ui.Add(text);
  ui.IconButton({right + 2, top, right + 24, top + 22}, Icon::kEdit, "Rename " + name,
                Action::kRename);
  ui.screen.name_field = {left - 5, top, limit, top + 22};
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
    JobName(ui, model.job_name, x + 72 + state_width + 6, y + 36, x + w, 12);
  }

  ui.Wave({x, y + 68, x + w, y + 102}, model);
  ui.StageBars(x, y + 114, w, model);
  ui.Line(x, y + 148, x + w);

  const RecordOptions& options = model.options;
  float next = y + 156;
  ui.Caption(x, next, w, "RECORDING OPTIONS");
  next += 20;
  ui.Segmented({x, next, x + w, next + 30}, {"Both", "Microphone", "System"},
               static_cast<int>(options.source), Action::kSetSource, "Source");
  next += 36;
  const std::string device = options.device.empty() ? "Default microphone" : options.device;
  ui.Select({x, next, x + w, next + 30}, "Device", device, "Device: " + device,
            Action::kDeviceMenu, options.source != SourceChoice::kSystem);
  next += 34;
  ui.Toggle(x, next, w, "Transcribe and label speakers automatically", options.process,
            Action::kToggleProcess, 0, true);
  next += 32;
  ui.Line(x, next, x + w);
  next += 8;

  if (model.jobs.empty()) {
    ui.Note("No jobs yet. Press record to create one.", {x, next, x + w, next + 30}, {12},
            Tone::kMuted);
  }
  for (int i = 0; i < 3 && i < static_cast<int>(model.jobs.size()) && next + 44 <= ui.bottom; ++i) {
    next = JobCard(ui, model, i, next);
  }
}

}  // namespace tinto::tray

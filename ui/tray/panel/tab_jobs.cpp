// The job list and the view of a job.
#include <algorithm>

#include "panel.hpp"
#include "tabs.hpp"

namespace tinto::tray {

namespace {

constexpr float kRow = 50;  // a card and the space under it
const char* const kStageNames[] = {"Record", "Transcribe", "Speakers"};

void Choice(Ui& ui, Rect box, const std::string& label, const std::string& value,
            const std::string& name, Action action, bool enabled, int arg = 0) {
  ui.Select(box, label, value, name + ": " + value, action, enabled, arg);
}

// The card of a stage: its state, its button and the options of its next run.
void StageCard(Ui& ui, const PanelModel& model, int index, float y) {
  static constexpr Icon kIcons[] = {Icon::kWave, Icon::kDoc, Icon::kPeople};
  const float x = kLeft, w = kContentWidth;
  const JobItem& job = model.viewed;
  const client::StageBar& stage = job.stages[static_cast<std::size_t>(index)];
  const bool pending = job.pending[static_cast<std::size_t>(index)];
  const float height = index == 0 ? 44.0f : 76.0f;
  ui.Card({x, y, x + w, y + height});
  ui.Glyph(kIcons[index], {x + 8, y + 6, x + 32, y + 36}, 14, Tone::kAccentText);
  ui.Note(kStageNames[index], {x + 40, y + 4, x + 180, y + 23}, {13, true}, Tone::kText);
  float text = x + 40;
  if (stage.failed) {
    ui.Glyph(Icon::kCross, {text, y + 23, text + 8, y + 39}, 8, Tone::kError);
    text += 14;
  }
  ui.Note(pending ? "Working\xE2\x80\xA6" : StageText(stage, index),
          {text, y + 22, x + w - 112, y + 40}, {11}, stage.failed ? Tone::kError : Tone::kMuted);

  const Rect button = {x + w - 106, y + 9, x + w - 8, y + 35};
  const StageAction act = StageActionFor(job, index);
  // A recording stops with the same control as everywhere else.
  if (index == 0 && job.recording) {
    ui.Button(button, "Stop", Icon::kStop, Action::kToggleRecording, ButtonKind::kPlain,
              CaptureEnabled(model.phase));
  } else if (act != StageAction::kNone) {
    const char* label = act == StageAction::kStop     ? "Stop"
                        : act == StageAction::kResume ? "Resume"
                        : act == StageAction::kStart  ? "Start"
                                                      : "Run again";
    const bool can = !pending && (act == StageAction::kStop ||
                                  (!job.audio_deleted && !(index == 0 && model.recording)));
    const bool primary = act == StageAction::kResume;
    ui.Button(button, label, act == StageAction::kStop ? Icon::kStop : Icon::kPlay,
              Action::kStageAct, primary ? ButtonKind::kPrimary : ButtonKind::kPlain, can, index);
    ui.screen.controls.back().name = std::string(label) + " " + kStageNames[index];
  }
  if (index == 0) return;

  // Options apply to the next start: not while the stage runs.
  const bool can = !stage.running && !pending && !job.audio_deleted;
  const float top = y + 42, bottom = y + 68;
  const StageOptions& options = model.stage_options;
  if (index == 1) {
    const std::string chosen = ChoiceText(options, Action::kModelMenu, 0);
    ui.Select({x + 8, top, x + 110, bottom}, "",
              options.model == 0 ? std::string("Auto model") : chosen, "Model: " + chosen,
              Action::kModelMenu, can);
    Choice(ui, {x + 116, top, x + 218, bottom}, "Lang",
           ChoiceText(options, Action::kLangMenu, 0), "Language", Action::kLangMenu, can);
    Choice(ui, {x + 224, top, x + w - 8, bottom}, "CPU",
           ChoiceText(options, Action::kThreadsMenu, index), "Transcribe threads",
           Action::kThreadsMenu, can, index);
  } else {
    Choice(ui, {x + 8, top, x + 159, bottom}, "Speakers",
           ChoiceText(options, Action::kSpeakersMenu, 0), "Speaker count", Action::kSpeakersMenu,
           can);
    Choice(ui, {x + 165, top, x + w - 8, bottom}, "CPU",
           ChoiceText(options, Action::kThreadsMenu, index), "Speakers threads",
           Action::kThreadsMenu, can, index);
  }
}

}  // namespace

std::pair<int, int> ListPage(Ui& ui, int total, int scroll, float y, float top, float pitch) {
  const float x = kLeft, w = kContentWidth;
  const float bottom = std::min(ui.bottom, kPanelSize.height - 6);
  // The last row needs no space under it.
  const int page = std::max(1, static_cast<int>((bottom - top + 6) / pitch));
  const int first = std::max(0, std::min(scroll, total - page));
  const int count = std::min(page, total);
  ui.screen.list_first = first;
  ui.screen.list_page = count;
  ui.screen.list_total = total;
  // The pages are buttons too, for the pointer, the keyboard and assistive technology.
  if (total > page) {
    const std::string range = std::to_string(first + 1) + "\xE2\x80\x93" +
                              std::to_string(first + page) + " of " + std::to_string(total);
    ui.Note(range, {x + 130, y, x + w - 56, y + 18}, {11, false, Align::kRight}, Tone::kMuted);
    ui.IconButton({x + w - 50, y - 3, x + w - 27, y + 20}, Icon::kChevronUp, "Scroll up",
                  Action::kScrollUp, first > 0);
    ui.IconButton({x + w - 23, y - 3, x + w, y + 20}, Icon::kChevronDown, "Scroll down",
                  Action::kScrollDown, first + page < total);
  }
  return {first, count};
}

void DrawJobsTab(Ui& ui, const PanelModel& model, int scroll) {
  const float x = kLeft, w = kContentWidth;
  float y = kContentTop;
  ui.Caption(x, y, 120, "ALL JOBS");
  if (model.jobs.empty()) {
    ui.Note("No jobs yet. Press record to create one.", {x, y + 24, x + w, y + 54}, {12},
            Tone::kMuted);
    return;
  }
  const float top = y + 26;
  const int total = static_cast<int>(model.jobs.size());
  const auto [first, count] = ListPage(ui, total, scroll, y, top, kRow);
  float next = top;
  for (int i = first; i < first + count; ++i) next = JobCard(ui, model, i, next);
}

void DrawJobView(Ui& ui, const PanelModel& model) {
  const float x = kLeft, w = kContentWidth;
  float y = kContentTop - 8;
  ui.Button({x, y, x + 90, y + 24}, "All jobs", Icon::kBack, Action::kShowJobs);
  const JobItem& job = model.viewed;
  if (job.id.empty()) {
    ui.Note("No jobs yet. Press record to create one.", {x, y + 34, x + w, y + 64}, {12},
            Tone::kMuted);
    return;
  }
  if (!model.notice.empty()) {
    ui.Note(model.notice, {x + 98, y, x + w, y + 24}, {11, false, Align::kRight},
            Tone::kAccentText);
  }
  y += 34;
  JobName(ui, job.Label(), x, y, x + w - 72, 15);
  ui.IconButton({x + w - 60, y, x + w - 32, y + 26}, Icon::kFolder, "Open job folder",
                Action::kOpenFolder);
  ui.IconButton({x + w - 28, y, x + w, y + 26}, Icon::kCopy, "Copy job ID", Action::kCopyId);
  const std::string length = job.recording ? model.clock : job.length;
  std::string meta = length.empty() ? job.when : job.when + "  \u00B7  " + length;
  if (job.audio_deleted) meta += "  \u00B7  Audio deleted";
  ui.Note(meta, {x, y + 24, x + w, y + 40}, {11}, Tone::kMuted);
  ui.Note(job.id, {x, y + 40, x + w, y + 56}, {10}, Tone::kMuted);
  y += 62;

  StageCard(ui, model, 0, y);
  StageCard(ui, model, 1, y + 50);
  StageCard(ui, model, 2, y + 132);
  y += 214;

  const bool has_text = !model.runs.transcribe.empty();
  const bool has_who = !model.runs.diarize.empty();
  ui.Caption(x, y, w, "ALIGN SPEAKERS WITH TEXT");
  y += 20;
  const auto run = [](const std::string& id) { return id.empty() ? "Latest" : RunLabel(id); };
  ui.Select({x, y, x + 120, y + 28}, "Text", run(model.align_text),
            "Text run: " + run(model.align_text), Action::kTextRunMenu, has_text);
  ui.Select({x + 126, y, x + 246, y + 28}, "Who", run(model.align_who),
            "Speaker run: " + run(model.align_who), Action::kWhoRunMenu, has_who);
  ui.Button({x + 252, y, x + w, y + 28}, "Align", Icon::kLink, Action::kAlign, ButtonKind::kPlain,
            has_text && has_who);
  y += 36;

  const bool busy = job.busy || job.pending[0] || job.pending[1] || job.pending[2];
  const float half = (w - 6) / 2;
  ui.Button({x, y, x + half, y + 30}, "Open transcript", Icon::kDoc, Action::kOpenTranscript,
            ButtonKind::kPrimary, model.has_transcript);
  ui.Button({x + half + 6, y, x + w, y + 30}, "Delete\u2026", Icon::kTrash, Action::kDelete,
            ButtonKind::kPlain, !busy);
}

}  // namespace tinto::tray

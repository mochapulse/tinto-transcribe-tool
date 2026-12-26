// The tray's panel layout over a recording canvas: tabs, controls, overlays, failed stages and
// scaling. No window or drawing library, so it also builds off Windows.
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "panel/panel.hpp"
#include "panel/widgets.hpp"
#include "tinto/job.hpp"

using namespace tinto::tray;
using tinto::client::Phase;

static int g_failures = 0;
#define CHECK(expr)                                                             \
  do {                                                                          \
    if (!(expr)) {                                                              \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " #expr "\n"; \
      ++g_failures;                                                             \
    }                                                                           \
  } while (0)

// The name field takes no more than tinto does: UTF-16 units are at least as many as characters.
static_assert(kMaxNameUnits <= tinto::kMaxJobNameLength);

namespace {

struct Recorder : ICanvas {
  std::vector<std::pair<Rect, Tone>> fills;
  std::vector<std::pair<Icon, Tone>> glyphs;
  std::vector<std::string> texts;
  void Fill(Rect box, float, Tone tone, float) override { fills.push_back({box, tone}); }
  void Stroke(Rect, float, Tone, float) override {}
  void Circle(float, float, float, Tone, float) override {}
  std::vector<Rect> text_boxes;
  void Text(const std::string& text, Rect box, TextStyle, Tone) override {
    texts.push_back(text);
    text_boxes.push_back(box);
  }
  float TextHeight(const std::string& text, float width, int size, bool bold) override {
    return std::ceil(TextWidth(text, size, bold) / width) * size * 1.4f;
  }
  float TextWidth(const std::string& text, int size, bool) override {
    return static_cast<float>(text.size()) * size * 0.5f;
  }
  void Glyph(Icon icon, Rect, int, Tone tone) override { glyphs.push_back({icon, tone}); }

  int Count(Icon icon, Tone tone) const {
    return static_cast<int>(std::count(glyphs.begin(), glyphs.end(), std::make_pair(icon, tone)));
  }
  bool Filled(Tone tone) const {
    return std::any_of(fills.begin(), fills.end(), [tone](const auto& f) { return f.second == tone; });
  }
  bool Wrote(const std::string& part) const {
    return std::any_of(texts.begin(), texts.end(),
                       [&](const std::string& t) { return t.find(part) != std::string::npos; });
  }
};

const Control* Find(const Screen& screen, Action action, int arg = 0) {
  for (const auto& control : screen.controls) {
    if (control.action == action && control.arg == arg) return &control;
  }
  return nullptr;
}

Screen Draw(Recorder& canvas, const PanelModel& model, const ViewState& view) {
  return DrawPanel(canvas, model, view, 0, 0);
}

bool UniqueIds(const Screen& screen) {
  std::vector<int> ids;
  for (const auto& control : screen.controls) ids.push_back(control.id());
  std::sort(ids.begin(), ids.end());
  return std::adjacent_find(ids.begin(), ids.end()) == ids.end();
}

bool Inside(const Screen& screen, Size size) {
  return std::all_of(screen.controls.begin(), screen.controls.end(), [size](const Control& c) {
    return c.box.left >= 0 && c.box.top >= 0 && c.box.right <= size.width &&
           c.box.bottom <= size.height && c.box.right > c.box.left && c.box.bottom > c.box.top;
  });
}

bool Overlap(const Rect& a, const Rect& b) {
  return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

PanelModel Recording() {
  PanelModel model;
  model.version = "9.9.9";
  model.phase = Phase::kRecording;
  model.state = "Recording";
  model.recording = model.job_recording = model.has_job = model.busy = true;
  model.job_id = "2026-12-25_10-30-00.412";
  model.job_name = "Untitled_4";
  model.stages[0].running = true;
  JobItem current;
  current.id = model.job_id;
  current.name = model.job_name;
  current.stages = model.stages;
  current.recording = current.busy = true;
  JobItem older;
  older.id = "2026-12-24_09-00-00.000";
  older.name = "Weekly sync";
  older.when = "Dec 24, 09:00";
  older.length = "00:47:10";
  older.stages = {{{1.0, false, false, false, true},
                   {1.0, false, false, false, true},
                   {1.0, false, false, false, true}}};
  JobItem unnamed;
  unnamed.id = "2026-12-23_16-00-00.000";
  JobItem oldest;
  oldest.id = "2026-12-22_16-00-00.000";
  oldest.name = "Not shown here";
  model.jobs = {current, older, unnamed, oldest};
  model.viewed = current;
  model.devices = {"Microphone Array", "USB headset"};
  return model;
}

}  // namespace

int main() {
  // Six tabs, on every tab, then the tab's own controls; all inside the panel with unique ids.
  for (int tab = 0; tab < kTabCount; ++tab) {
    Recorder canvas;
    ViewState view;
    view.tab = static_cast<Tab>(tab);
    const Screen screen = Draw(canvas, Recording(), view);
    for (int i = 0; i < kTabCount; ++i) {
      const Control* control = Find(screen, Action::kSelectTab, i);
      CHECK(control && control->role == Role::kTab && control->enabled);
      CHECK(control && (control->name.find("selected") != std::string::npos) == (i == tab));
    }
    CHECK(Find(screen, Action::kThemeMenu));
    CHECK(UniqueIds(screen));
    CHECK(Inside(screen, PanelSize(view)));
  }
  // Capture: record or stop, rename, the job card and its folder. No name field.
  {
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), {});
    const Control* record = Find(screen, Action::kToggleRecording);
    CHECK(record && record->enabled && record->name == "Stop recording");
    CHECK(Find(screen, Action::kRename) && Find(screen, Action::kShowJob));
    CHECK(canvas.Wrote("Untitled_4"));
    // The name takes a double click; the field that edits it stays inside the panel.
    const Control* name = Find(screen, Action::kName);
    CHECK(name && !name->focusable);
    CHECK(screen.name_field.right > screen.name_field.left + 100 &&
          screen.name_field.right <= kPanelSize.width);
    // The three newest jobs; an unnamed one shows its ID.
    CHECK(Find(screen, Action::kShowJob, 0) && Find(screen, Action::kShowJob, 2) &&
          !Find(screen, Action::kShowJob, 3));
    CHECK(canvas.Wrote("Weekly sync") && canvas.Wrote("00:47:10"));
    CHECK(canvas.Wrote("2026-12-23_16-00-00.000") && !canvas.Wrote("Not shown here"));
    // Source, device and automatic processing.
    CHECK(Find(screen, Action::kSetSource, 0)->name.find("selected") != std::string::npos);
    CHECK(Find(screen, Action::kSetSource, 1) && Find(screen, Action::kSetSource, 2));
    CHECK(Find(screen, Action::kDeviceMenu)->enabled);
    CHECK(Find(screen, Action::kDeviceMenu)->name == "Device: Default microphone");
    CHECK(Find(screen, Action::kToggleProcess)->name.find(", on") != std::string::npos);
    CHECK(UniqueIds(screen));
    PanelModel system = Recording();
    system.options = {SourceChoice::kSystem, "USB headset", false};
    Recorder other;
    const Screen off = Draw(other, system, {});
    CHECK(!Find(off, Action::kDeviceMenu)->enabled);
    CHECK(Find(off, Action::kToggleProcess)->name.find(", off") != std::string::npos);
    PanelModel idle;
    Recorder empty;
    const Screen none = Draw(empty, idle, {});
    CHECK(Find(none, Action::kToggleRecording)->name == "Start recording");
    CHECK(!Find(none, Action::kRename) && !Find(none, Action::kShowJob) &&
          !Find(none, Action::kName));
    CHECK(none.name_field.right == 0);
    PanelModel processing = Recording();
    processing.phase = Phase::kTranscribing;
    Recorder busy;
    CHECK(!Find(Draw(busy, processing, {}), Action::kToggleRecording)->enabled);
  }
  // Job view: rename, folder, stop while recording; no delete while a stage runs.
  {
    ViewState view;
    view.tab = Tab::kJobs;
    view.job_view = true;
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), view);
    CHECK(Find(screen, Action::kShowJobs) && Find(screen, Action::kRename) &&
          Find(screen, Action::kOpenFolder) && Find(screen, Action::kToggleRecording));
    CHECK(!Find(screen, Action::kDelete)->enabled);
    CHECK(Find(screen, Action::kSelectTab, 1)->name.find("selected") != std::string::npos);
    CHECK(UniqueIds(screen));
    CHECK(Find(screen, Action::kName) && screen.name_field.right > screen.name_field.left + 100);
    PanelModel done = Recording();
    done.phase = Phase::kReady;
    done.recording = done.job_recording = done.busy = false;
    done.stages[0] = {1.0, false, false, false, true};
    done.viewed = done.jobs[1];  // any listed job can be viewed
    Recorder ready;
    const Screen after = Draw(ready, done, view);
    CHECK(Find(after, Action::kDelete)->enabled && !Find(after, Action::kToggleRecording));
    CHECK(ready.Wrote("Weekly sync") && ready.Wrote("00:47:10"));
  }
  // Jobs tab: every job, scrolled by rows, with buttons that page for pointer, keyboard and
  // assistive technology.
  {
    PanelModel model = Recording();
    model.jobs.clear();
    for (int i = 0; i < 23; ++i) {
      JobItem job;
      job.id = "job-" + std::to_string(i);
      job.name = "Meeting " + std::to_string(i);
      model.jobs.push_back(job);
    }
    ViewState view;
    view.tab = Tab::kJobs;
    Recorder canvas;
    const Screen top = Draw(canvas, model, view);
    CHECK(top.list_total == 23 && top.list_first == 0 && top.list_page >= 7);
    CHECK(Find(top, Action::kShowJob, 0) && !Find(top, Action::kShowJob, top.list_page));
    CHECK(!Find(top, Action::kScrollUp)->enabled && Find(top, Action::kScrollDown)->enabled);
    CHECK(Find(top, Action::kScrollDown)->name == "Scroll down");
    CHECK(canvas.Wrote("ALL JOBS") && canvas.Wrote("of 23"));
    CHECK(UniqueIds(top) && Inside(top, PanelSize(view)));
    view.scroll = 1000;  // past the end: the last page
    Recorder end;
    const Screen last = Draw(end, model, view);
    CHECK(last.list_first == 23 - last.list_page && Find(last, Action::kShowJob, 22));
    CHECK(Find(last, Action::kScrollUp)->enabled && !Find(last, Action::kScrollDown)->enabled);
    CHECK(ScrolledTo(top, 3) == 3 && ScrolledTo(top, -3) == 0);
    CHECK(ScrolledTo(top, 100) == 23 - top.list_page);
    // Moving the focus past the last shown row scrolls one row and keeps going.
    int focus = Control{Action::kShowJob, top.list_page - 1}.id();
    view.scroll = 0;
    CHECK(ScrollFocus(top, false, view, focus));
    CHECK(view.scroll == 1 && focus == (Control{Action::kShowJob, top.list_page}.id()));
    focus = Control{Action::kShowJob, last.list_first}.id();
    CHECK(ScrollFocus(last, true, view, focus));
    CHECK(view.scroll == last.list_first - 1);
    focus = Control{Action::kShowJob, 2}.id();
    CHECK(!ScrollFocus(top, false, view, focus));
    // A banner leaves fewer rows, none of them under it.
    model.message = "transcribe: failed";
    Recorder other;
    view.scroll = 0;
    const Screen banner = Draw(other, model, view);
    CHECK(banner.list_page > 0 && banner.list_page < top.list_page);
  }
  // Job view: each stage offers what its state allows, with the options of the next run.
  {
    PanelModel model = Recording();
    model.phase = Phase::kReady;
    model.recording = model.job_recording = model.busy = false;
    JobItem job = model.jobs[1];
    job.stages = {{{1.0, false, false, false, true}, {0.63, false, false, true, false}, {}}};
    model.viewed = job;
    ViewState view;
    view.tab = Tab::kJobs;
    view.job_view = true;
    Recorder canvas;
    const Screen screen = Draw(canvas, model, view);
    CHECK(!Find(screen, Action::kStageAct, 0));
    CHECK(Find(screen, Action::kStageAct, 1)->name == "Resume Transcribe");
    CHECK(Find(screen, Action::kStageAct, 2)->name == "Start Speakers");
    CHECK(Find(screen, Action::kModelMenu) && Find(screen, Action::kLangMenu) &&
          Find(screen, Action::kThreadsMenu, 1) && Find(screen, Action::kThreadsMenu, 2) &&
          Find(screen, Action::kSpeakersMenu));
    CHECK(Find(screen, Action::kCopyId) && Find(screen, Action::kOpenFolder));
    CHECK(!Find(screen, Action::kOpenTranscript)->enabled);
    CHECK(!Find(screen, Action::kAlign)->enabled);
    CHECK(Find(screen, Action::kDelete)->enabled);
    CHECK(UniqueIds(screen) && Inside(screen, PanelSize(view)));
    CHECK(StageActionFor(job, 1) == StageAction::kResume);
    CHECK(StageActionFor(job, 2) == StageAction::kStart);
    job.stages[1] = {0.4, true, false, false, false};
    job.stages[2] = {1.0, false, false, false, true};
    job.busy = true;
    model.viewed = job;
    Recorder running;
    const Screen busy = Draw(running, model, view);
    CHECK(Find(busy, Action::kStageAct, 1)->name == "Stop Transcribe");
    CHECK(Find(busy, Action::kStageAct, 2)->name == "Run again Speakers");
    CHECK(!Find(busy, Action::kModelMenu)->enabled && !Find(busy, Action::kDelete)->enabled);
    // While a command for a stage has no answer yet it cannot be pressed again.
    job.stages[1] = {};
    job.busy = false;
    job.pending[1] = true;
    model.viewed = job;
    Recorder waiting;
    const Screen pending = Draw(waiting, model, view);
    CHECK(!Find(pending, Action::kStageAct, 1)->enabled && !Find(pending, Action::kDelete)->enabled);
    // Without audio nothing can be started again.
    job.pending[1] = false;
    job.audio_deleted = true;
    model.viewed = job;
    Recorder gone;
    const Screen silent = Draw(gone, model, view);
    CHECK(!Find(silent, Action::kStageAct, 1)->enabled &&
          !Find(silent, Action::kStageAct, 2)->enabled);
    CHECK(gone.Wrote("Audio deleted"));
    // Runs make the transcript openable and alignable.
    job.audio_deleted = false;
    model.viewed = job;
    model.runs.job_id = job.id;
    model.runs.transcribe = {{"2026-12-24_09-10-00.000", "small", "complete", "", "", true, 0, "t"}};
    model.runs.diarize = {{"2026-12-24_09-20-00.000", "d", "complete", "", "", true, 2, ""}};
    model.has_transcript = true;
    Recorder ran;
    const Screen after = Draw(ran, model, view);
    CHECK(Find(after, Action::kOpenTranscript)->enabled && Find(after, Action::kAlign)->enabled);
    CHECK(Find(after, Action::kTextRunMenu)->enabled && Find(after, Action::kWhoRunMenu)->enabled);
    CHECK(Find(after, Action::kTextRunMenu)->name == "Text run: Latest");
  }
  // Stage, run and delete choices.
  {
    using tinto::app::Stage;
    StageOptions options;
    const auto plain = MakeStageRequest("j", Stage::kTranscribe, options);
    CHECK(plain.job_id == "j" && plain.stage == Stage::kTranscribe && !plain.model &&
          !plain.lang && !plain.threads && !plain.speakers);
    options = {1, 1, {3, 1}, 2};
    const auto text = MakeStageRequest("j", Stage::kTranscribe, options);
    CHECK(text.model == std::string("turbo") && text.lang == std::string("es") &&
          text.threads == 8 && !text.speakers);
    const auto who = MakeStageRequest("j", Stage::kDiarize, options);
    CHECK(!who.model && !who.lang && who.threads == 2 && who.speakers == 2);
    const auto record = MakeStageRequest("j", Stage::kRecord, options);
    CHECK(!record.model && !record.threads && !record.speakers);
    PanelModel model = Recording();
    model.runs.transcribe = {{"2026-12-24_09-10-00.000", "small"}, {"2026-12-24_11-00-00.000", "base"}};
    const Rect anchor{18, 420, 138, 448};
    Dropdown list = ChoiceDropdown(model, Control{Action::kTextRunMenu}.id(), anchor);
    CHECK(list.items.size() == 3 && list.items[0] == "Latest" && list.checked == 0);
    Choose(model, list, 1);  // newest first
    CHECK(model.align_text == "2026-12-24_11-00-00.000");
    list = ChoiceDropdown(model, Control{Action::kTextRunMenu}.id(), anchor);
    CHECK(list.checked == 1);
    // A run that arrives while the list is open does not shift the choice.
    model.runs.transcribe.push_back({"2026-12-24_12-00-00.000", "small"});
    Choose(model, list, 2);
    CHECK(model.align_text == "2026-12-24_09-10-00.000");
    list = ChoiceDropdown(model, Control{Action::kThreadsMenu, 2}.id(), anchor);
    Choose(model, list, 2);
    CHECK(model.stage_options.threads[1] == 2 && model.stage_options.threads[0] == 0);
    ViewState view;
    view.tab = Tab::kJobs;
    view.job_view = true;
    view.dropdown = list;
    CHECK(CloseOverlay(view) == (Control{Action::kThreadsMenu, 2}.id()));
    view.dropdown = DeleteDropdown(anchor);
    CHECK(view.dropdown.items.size() == 3);
    Recorder canvas;
    const Screen menu = Draw(canvas, model, view);
    CHECK(Find(menu, Action::kAskDelete, 0) && Find(menu, Action::kAskDelete, 2));
    CHECK(CloseOverlay(view) == Control{Action::kDelete}.id());
    // The dialog names what goes to the trash and how to get it back.
    using tinto::app::DeleteTarget;
    const Dialog whole = DeleteDialog("Sync", DeleteTarget::kJob);
    const Dialog text_only = DeleteDialog("Sync", DeleteTarget::kTranscript);
    const Dialog audio = DeleteDialog("Sync", DeleteTarget::kAudio);
    CHECK(whole.destructive && text_only.destructive && audio.destructive);
    CHECK(whole.title == "Delete job?" && text_only.title == "Delete transcripts?" &&
          audio.title == "Delete audio?");
    for (const Dialog* dialog : {&whole, &text_only, &audio}) {
      CHECK(dialog->body.find("Trash tab") != std::string::npos &&
            dialog->body.find("tinto restore") == std::string::npos);
    }
    CHECK(text_only.body.find("Sync") != std::string::npos);
  }
  // A failed stage is a cross in the error color, on the capture tab and in the job view.
  {
    PanelModel failed = Recording();
    failed.phase = Phase::kFailed;
    failed.recording = failed.job_recording = false;
    failed.stages = {{{1.0, false, false, false, true}, {0.4, false, true, false, false}, {}}};
    failed.jobs[0].stages = failed.stages;
    failed.viewed = failed.jobs[0];
    failed.message = "transcribe: the model file is missing";
    Recorder canvas;
    const Screen screen = Draw(canvas, failed, {});
    CHECK(canvas.Count(Icon::kCross, Tone::kError) >= 2);  // the stage label and the card's dot
    CHECK(canvas.Wrote("Transcribe failed"));
    CHECK(screen.text.find("the model file is missing") != std::string::npos);
    ViewState view;
    view.tab = Tab::kJobs;
    view.job_view = true;
    Recorder detail;
    Draw(detail, failed, view);
    CHECK(detail.Count(Icon::kCross, Tone::kError) == 1);
  }
  // Trash: what was deleted, the days left and a restore button for each entry.
  {
    using tinto::app::DeleteTarget;
    ViewState view;
    view.tab = Tab::kTrash;
    PanelModel model = Recording();
    Recorder waiting;
    const Screen before = Draw(waiting, model, view);
    CHECK(waiting.Wrote("Reading the trash") && !Find(before, Action::kRestore));
    model.trash_read = true;
    Recorder none;
    const Screen empty = Draw(none, model, view);
    CHECK(none.Wrote("Trash is empty") && !Find(empty, Action::kRestore));
    CHECK(none.Wrote("Kept for 15 days, then removed for good."));
    model.trash = {{"e1", "j1", DeleteTarget::kJob, "Weekly sync", "", 3},
                   {"e2", "j2", DeleteTarget::kAudio, "", "", 1},
                   {"e3", "j1", DeleteTarget::kTranscript, "Weekly sync", "", 15}};
    model.restoring = {"e3"};
    Recorder canvas;
    const Screen screen = Draw(canvas, model, view);
    CHECK(canvas.Wrote("Weekly sync") && canvas.Wrote("Whole job  \xC2\xB7  3 days left"));
    CHECK(canvas.Wrote("j2") && canvas.Wrote("Audio  \xC2\xB7  1 day left"));
    CHECK(canvas.Wrote("Transcripts  \xC2\xB7  15 days left") && canvas.Wrote("Restoring"));
    CHECK(Find(screen, Action::kRestore, 0) &&
          Find(screen, Action::kRestore, 0)->name == "Restore Weekly sync, whole job");
    CHECK(Find(screen, Action::kRestore, 1) && Find(screen, Action::kRestore, 2));
    CHECK(screen.list_total == 3 && !Find(screen, Action::kScrollDown));
    CHECK(UniqueIds(screen) && Inside(screen, PanelSize(view)));
    model.notice = "Restored Weekly sync";
    Recorder said;
    Draw(said, model, view);
    CHECK(said.Wrote("Restored Weekly sync"));
    // A list that cannot be read says why.
    model.trash.clear();
    model.trash_error = "trash: cannot read the folder";
    Recorder broken;
    const Screen failed = Draw(broken, model, view);
    CHECK(failed.text.find("cannot read the folder") != std::string::npos);
    CHECK(!broken.Wrote("Trash is empty"));
    // A long list scrolls like the job list.
    model.trash_error.clear();
    model.notice.clear();
    model.restoring.clear();
    for (int i = 0; i < 20; ++i) {
      model.trash.push_back({"t" + std::to_string(i), "j", DeleteTarget::kJob, "Old", "", 2});
    }
    Recorder first;
    const Screen top = Draw(first, model, view);
    CHECK(top.list_total == 20 && top.list_page >= 7 && first.Wrote("of 20"));
    CHECK(Find(top, Action::kScrollDown)->enabled && !Find(top, Action::kRestore, top.list_page));
    CHECK(UniqueIds(top) && Inside(top, PanelSize(view)));
    int focus = Control{Action::kRestore, top.list_page - 1}.id();
    CHECK(ScrollFocus(top, false, view, focus));
    CHECK(view.scroll == 1 && focus == (Control{Action::kRestore, top.list_page}.id()));
    // The notice takes a line too: nothing of the pager is drawn over it, at any list length.
    view.scroll = 0;
    model.notice = "Restored Weekly sync";
    const std::vector<tinto::app::TrashEntry> entries = model.trash;
    for (std::size_t count = 1; count <= 12; ++count) {
      model.trash.assign(entries.begin(), entries.begin() + count);
      Recorder noticed;
      const Screen shown = Draw(noticed, model, view);
      CHECK(shown.list_page == std::min<int>(8, static_cast<int>(count)));
      CHECK((Find(shown, Action::kScrollDown) != nullptr) == (count > 8));
      const auto at = std::find(noticed.texts.begin(), noticed.texts.end(), model.notice);
      CHECK(at != noticed.texts.end());
      if (at == noticed.texts.end()) continue;
      const Rect notice = noticed.text_boxes[at - noticed.texts.begin()];
      for (std::size_t i = 0; i < noticed.texts.size(); ++i) {
        if (noticed.texts[i] != model.notice) CHECK(!Overlap(notice, noticed.text_boxes[i]));
      }
      for (const Control& control : shown.controls) CHECK(!Overlap(notice, control.box));
    }
  }
  // Setup: the machine, the options, the two runs and the CUDA add-on.
  {
    ViewState view;
    view.tab = Tab::kSetup;
    PanelModel model = Recording();
    tinto::app::HealthResult health;
    health.version = "9.9.9";
    health.has_profile = true;
    health.cores_physical = 8;
    health.ram_gb = 16;
    health.assets = {{"ggml-large-v3-turbo.bin", "ready", false},
                     {"diarization/segmentation.onnx", "ready", false}};
    model.health = health;
    model.setup_options.verify = true;
    Recorder canvas;
    const Screen screen = Draw(canvas, model, view);
    CHECK(canvas.Wrote("8 cores") && canvas.Wrote("Transcription: large-v3-turbo"));
    CHECK(canvas.Wrote("Speakers: ready"));
    PanelModel unset = model;
    unset.health->has_profile = false;
    Recorder bare;
    CHECK(Draw(bare, unset, view).text.find(". . ") == std::string::npos);
    CHECK(Draw(bare, unset, view).text.find("computer.. ") == std::string::npos);
    for (const Action action : {Action::kToggleLazy, Action::kToggleVerify,
                                Action::kToggleSkipModels, Action::kToggleClip, Action::kCalibrate,
                                Action::kRunSetup, Action::kCuda}) {
      CHECK(Find(screen, action) && Find(screen, action)->enabled);
    }
    CHECK(Find(screen, Action::kToggleVerify)->name == "Verify real speed, on");
    CHECK(UniqueIds(screen) && Inside(screen, PanelSize(view)));
    // While a task runs it shows its progress and nothing else can be started.
    model.task = Task::kCalibrate;
    model.task_lines = {"calibrate: measuring small"};
    Recorder running;
    const Screen busy = Draw(running, model, view);
    CHECK(running.Wrote("Calibration is running") && running.Wrote("measuring small"));
    CHECK(busy.text.find("measuring small") != std::string::npos);
    CHECK(!Find(busy, Action::kCalibrate)->enabled && !Find(busy, Action::kRunSetup)->enabled);
    CHECK(!Find(busy, Action::kCuda)->enabled && !Find(busy, Action::kToggleLazy)->enabled);
    // How it ended: the error, or what was picked.
    model.task = Task::kNone;
    model.done_task = Task::kCalibrate;
    model.task_error = "calibrate: no network";
    Recorder failed;
    Draw(failed, model, view);
    CHECK(failed.Wrote("no network") && !failed.Wrote("finished"));
    model.task_error.clear();
    model.setup = tinto::app::SetupResult{};
    model.setup->profile.transcription_model = "small";
    Recorder done;
    Draw(done, model, view);
    CHECK(done.Wrote("Calibration finished.") && done.Wrote("Transcription model: small"));
    // Ending with a problem is not shown as a plain success, and the reason is there.
    model.setup->warnings = {"calibrate: the built-in model was not downloaded: download failed"};
    Recorder warned;
    const Screen problem = Draw(warned, model, view);
    CHECK(warned.Wrote("Calibration finished with problems") && !warned.Wrote("finished."));
    CHECK(problem.text.find("download failed") != std::string::npos);
    model.setup->warnings.clear();
    // A CUDA report names the size; the confirmation names it again.
    model.done_task = Task::kCudaCheck;
    model.cuda = tinto::app::CudaSetupResult{};
    model.cuda->compatible = true;
    model.cuda->download_bytes = 640u * 1024 * 1024;
    CHECK(CudaInstallable(*model.cuda));
    Recorder report;
    Draw(report, model, view);
    CHECK(report.Wrote("640 MB"));
    const Dialog ask = CudaDialog(model.cuda->download_bytes);
    CHECK(ask.action == Action::kCuda && ask.bytes == model.cuda->download_bytes);
    CHECK(ask.body.find("640 MB") != std::string::npos);
    view.dialog = ask;
    CHECK(CloseOverlay(view) == Control{Action::kCuda}.id());
    model.cuda->installed = true;
    CHECK(!CudaInstallable(*model.cuda));
    model.cuda->backend.available = true;
    Recorder ready;
    const Screen gpu = Draw(ready, model, view);
    CHECK(ready.Wrote("GPU (CUDA) ready") && !Find(gpu, Action::kCuda)->enabled);
  }
  // Health: the answer in words, the rows, and doctor's detail.
  {
    ViewState view;
    view.tab = Tab::kHealth;
    PanelModel model = Recording();
    model.checking = true;
    Recorder first;
    const Screen empty = Draw(first, model, view);
    CHECK(first.Wrote("Checking"));
    CHECK(!Find(empty, Action::kCheckHealth)->enabled && !Find(empty, Action::kDoctor)->enabled);
    model.checking = false;
    tinto::app::HealthResult health;
    health.version = "9.9.9";
    health.outcome = {tinto::app::ErrorKind::kFailed, ""};
    health.models_total = 4;
    health.models_ready = 2;
    health.models_pending = 1;
    health.audio = {true, "WASAPI", 2, 1};
    health.assets = {{"ggml-small.bin", "missing", true}};
    health.data_dir = "C:\\data";
    model.health = health;
    Recorder canvas;
    const Screen screen = Draw(canvas, model, view);
    CHECK(canvas.Wrote("Setup is incomplete") && canvas.Count(Icon::kCross, Tone::kError) == 1);
    CHECK(canvas.Wrote("2 of 4 ready, 1 pending") && canvas.Wrote("2 in, 1 out"));
    CHECK(!canvas.Wrote("ggml-small.bin"));
    CHECK(Find(screen, Action::kCheckHealth)->enabled && Find(screen, Action::kDoctor)->enabled);
    CHECK(UniqueIds(screen) && Inside(screen, PanelSize(view)));
    model.health_detailed = true;
    model.health->ready = true;
    model.health->outcome = {};
    Recorder doctor;
    const Screen detail = Draw(doctor, model, view);
    CHECK(doctor.Wrote("Ready to record") && doctor.Wrote("ggml-small.bin"));
    CHECK(detail.text.find("Data: C:\\data") != std::string::npos);
    // A long data folder wraps instead of being cut.
    const std::string folder = model.health->data_dir;
    model.health->data_dir = "C:\\Users\\a-rather-long-account-name\\OneDrive - Company\\Documents\\tinto data";
    Recorder wrapped;
    Draw(wrapped, model, view);
    const auto at = std::find(wrapped.texts.begin(), wrapped.texts.end(),
                              "Data: " + model.health->data_dir);
    CHECK(at != wrapped.texts.end());
    if (at != wrapped.texts.end()) {
      const Rect box = wrapped.text_boxes[at - wrapped.texts.begin()];
      CHECK(box.bottom - box.top >= wrapped.TextHeight(*at, box.right - box.left, 11, false));
      CHECK(box.bottom <= kPanelSize.height);
      for (std::size_t i = at - wrapped.texts.begin() + 1; i < wrapped.texts.size(); ++i) {
        CHECK(wrapped.text_boxes[i].top >= box.bottom);
      }
    }
    model.health->data_dir = folder;
    // A report that could not be built shows why.
    model.health = tinto::app::HealthResult{};
    model.health->outcome = {tinto::app::ErrorKind::kFailed, "health: the profile is from an older tinto"};
    Recorder broken;
    Draw(broken, model, view);
    CHECK(broken.Wrote("older tinto") && !broken.Wrote("Profile"));
  }
  // Help: the version, update and quit. Update waits for anything that runs.
  {
    ViewState view;
    view.tab = Tab::kHelp;
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), view);
    CHECK(Find(screen, Action::kQuit) && canvas.Wrote("tinto 9.9.9"));
    CHECK(!Find(screen, Action::kUpdate)->enabled && canvas.Wrote("Update waits"));
    PanelModel idle;
    CHECK(UpdateBlocker(idle).empty());
    Recorder free;
    const Screen open = Draw(free, idle, view);
    CHECK(Find(open, Action::kUpdate)->enabled && !free.Wrote("Update waits"));
    CHECK(Inside(open, PanelSize(view)));
    for (const int which : {0, 1, 2, 3}) {
      PanelModel model;
      if (which == 0) model.recording = true;
      if (which == 1) model.busy = true;
      if (which == 2) {
        model.jobs.push_back({});
        model.jobs.back().busy = true;
      }
      if (which == 3) model.task = Task::kSetup;
      CHECK(!UpdateBlocker(model).empty());
    }
    view.dialog = UpdateDialog();
    CHECK(view.dialog.action == Action::kUpdate && !view.dialog.destructive);
    Recorder asking;
    const Screen dialog = Draw(asking, idle, view);
    CHECK(Find(dialog, Action::kConfirm) && Find(dialog, Action::kCancel));
    CHECK(CloseOverlay(view) == Control{Action::kUpdate}.id());
  }
  // A drop-down and a dialog take over: what is under them cannot be pressed.
  {
    ViewState view;
    view.dropdown = ThemeDropdown(Theme::Light, {278, 8, 344, 32});
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), view);
    CHECK(!Find(screen, Action::kSelectTab, 1));
    CHECK(Find(screen, Action::kSetTheme, 0) && Find(screen, Action::kSetTheme, 2));
    CHECK(Find(screen, Action::kSetTheme, 1)->name.find("selected") != std::string::npos);
    const Control* outside = Find(screen, Action::kDismiss);
    CHECK(outside && !outside->focusable && screen.controls.front().action == Action::kDismiss);
    CHECK(Inside(screen, PanelSize(view)));
  }
  {
    ViewState view;
    view.dialog = {true, "Delete job?", "It goes to the trash.", "Delete", Action::kDelete, true};
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), view);
    CHECK(screen.controls.size() == 2 && screen.controls[0].action == Action::kCancel &&
          screen.controls[1].action == Action::kConfirm);
    CHECK(canvas.Filled(Tone::kError));
    CHECK(screen.text.find("It goes to the trash.") != std::string::npos);
  }
  // The dialog grows with its text: a long job name leaves the whole body readable.
  {
    ViewState view;
    const std::string name(120, 'n');
    const std::string body = "\"" + name + "\" goes to the trash. Restore it "
                             "from the Trash tab within 15 days.";
    view.dialog = {true, "Delete job?", body, "Delete", Action::kDelete, true};
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), view);
    const auto at = std::find(canvas.texts.begin(), canvas.texts.end(), body);
    CHECK(at != canvas.texts.end());
    if (at != canvas.texts.end()) {
      const Rect box = canvas.text_boxes[at - canvas.texts.begin()];
      CHECK(box.bottom - box.top >= canvas.TextHeight(body, box.right - box.left, 12, false));
      CHECK(Find(screen, Action::kCancel)->box.top >= box.bottom);
      CHECK(Find(screen, Action::kConfirm)->box.top >= box.bottom);
    }
    CHECK(Inside(screen, PanelSize(view)));
  }
  // The right-click menu.
  {
    ViewState view;
    view.menu = true;
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), view);
    CHECK(screen.controls.front().action == Action::kToggleRecording &&
          screen.controls.front().name == "Stop recording");
    CHECK(Find(screen, Action::kShowCurrentJob) && Find(screen, Action::kRecordingOptions) &&
          Find(screen, Action::kCycleTheme) &&
          Find(screen, Action::kQuit));
    for (const Tab tab : {Tab::kJobs, Tab::kTrash, Tab::kSetup, Tab::kHealth}) {
      CHECK(Find(screen, Action::kSelectTab, static_cast<int>(tab)));
    }
    for (const auto& control : screen.controls) CHECK(control.role == Role::kMenuItem);
    CHECK(UniqueIds(screen) && Inside(screen, PanelSize(view)));
    // A new recording is offered while the last one is still processed, not while it stops.
    PanelModel processing = Recording();
    processing.phase = Phase::kDiarizing;
    processing.recording = false;
    Recorder a;
    CHECK(Find(Draw(a, processing, view), Action::kToggleRecording)->enabled);
    processing.phase = Phase::kStopping;
    Recorder b;
    CHECK(!Find(Draw(b, processing, view), Action::kToggleRecording)->enabled);
    Recorder c;
    CHECK(!Find(Draw(c, PanelModel{}, view), Action::kShowCurrentJob)->enabled);
  }
  // Closing a drop-down or dialog gives the focus back to the control that opened it.
  {
    ViewState view;
    view.dropdown = ThemeDropdown(Theme::Light, {262, 8, 344, 32});
    CHECK(CloseOverlay(view) == Control{Action::kThemeMenu}.id() && !view.dropdown.open);
    view.dialog = {true, "Delete job?", "body", "Delete", Action::kDelete, true};
    CHECK(CloseOverlay(view) == Control{Action::kDelete}.id() && !view.dialog.open);
    CHECK(CloseOverlay(view) == 0);
    view.dropdown = DeviceDropdown({"USB headset"}, "USB headset", {18, 310, 342, 340});
    CHECK(view.dropdown.checked == 1 && view.dropdown.items.size() == 2);
    CHECK(CloseOverlay(view) == Control{Action::kDeviceMenu}.id());
  }
  // More devices than fit: the list stays inside the panel.
  {
    ViewState view;
    view.dropdown = DeviceDropdown(std::vector<std::string>(40, "mic"), "", {18, 310, 342, 340});
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), view);
    CHECK(Inside(screen, PanelSize(view)));
  }
  // What `record` is asked for. A chosen device with "Both" must not drop the system audio.
  {
    using tinto::app::Source;
    const auto both = MakeRecordRequest({});
    CHECK(both.source == Source::kDefault && both.device.empty() && both.process && !both.name);
    const auto chosen = MakeRecordRequest({SourceChoice::kBoth, "USB headset", false});
    CHECK(chosen.source == Source::kBoth && chosen.device == "USB headset" && !chosen.process);
    const auto mic = MakeRecordRequest({SourceChoice::kMicrophone, "USB headset", true});
    CHECK(mic.source == Source::kInput && mic.device == "USB headset");
    const auto system = MakeRecordRequest({SourceChoice::kSystem, "USB headset", true});
    CHECK(system.source == Source::kSystem && system.device.empty());
  }
  // A job card is told apart by its date and length too, not only by its name.
  {
    ViewState view;
    view.tab = Tab::kJobs;
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), view);
    const Control* card = Find(screen, Action::kShowJob, 1);
    CHECK(card && card->name == "Open job Weekly sync, Dec 24, 09:00, 00:47:10, Ready");
  }
  // A blank or unchanged name keeps the previous one.
  CHECK(IsNewName("Untitled_4", "Budget review"));
  CHECK(IsNewName("", "Budget"));
  CHECK(!IsNewName("Untitled_4", "Untitled_4"));
  CHECK(!IsNewName("Untitled_4", "") && !IsNewName("Untitled_4", " \t "));
  // However long the message, every control of a screen stays reachable under the banner.
  {
    PanelModel model = Recording();
    model.phase = Phase::kReady;
    model.has_transcript = true;
    const std::string message = std::string(1500, 'e');
    for (const Tab tab : {Tab::kCapture, Tab::kJobs, Tab::kSetup, Tab::kHealth, Tab::kHelp}) {
      ViewState view;
      view.tab = tab;
      view.job_view = tab == Tab::kJobs;
      Recorder clean, covered;
      model.message.clear();
      const Screen without = Draw(clean, model, view);
      model.message = message;
      const Screen with = Draw(covered, model, view);
      for (const Control& control : without.controls) {
        if (control.action != Action::kShowJob) CHECK(Find(with, control.action, control.arg));
      }
      // It is shortened on screen, read in full, and a press shows more of it.
      CHECK(with.text.find(message) != std::string::npos && !covered.Wrote(message));
      CHECK(covered.Wrote("e\xE2\x80\xA6"));
      const Control* more = Find(with, Action::kToggleBanner);
      CHECK(more && more->name == "Show the whole error message");
      CHECK(UniqueIds(with) && Inside(with, PanelSize(view)));
    }
    // A short message is shown in full and is not a button.
    model.message = "transcribe: failed";
    Recorder canvas;
    CHECK(!Find(Draw(canvas, model, {}), Action::kToggleBanner) && canvas.Wrote(model.message));
  }
  // Opened, the error banner is as tall as its text and covers no control.
  {
    PanelModel model = Recording();
    model.message = std::string(400, 'e');
    ViewState view;
    view.banner_open = true;
    Recorder canvas;
    const Screen screen = Draw(canvas, model, view);
    const Control* less = Find(screen, Action::kToggleBanner);
    CHECK(less && less->name == "Shorten the error message");
    const auto at = std::find(canvas.texts.begin(), canvas.texts.end(), model.message);
    CHECK(at != canvas.texts.end());
    if (at != canvas.texts.end()) {
      const Rect box = canvas.text_boxes[at - canvas.texts.begin()];
      CHECK(box.bottom - box.top >= canvas.TextHeight(model.message, box.right - box.left, 11, false));
      CHECK(box.bottom <= kPanelSize.height);
      for (const auto& control : screen.controls) {
        if (control.action != Action::kToggleBanner) CHECK(control.box.bottom <= box.top);
      }
    }
  }
  // The record button takes the focus only when a screen opens, never as a stand-in for a
  // control that went away: the next Enter would start or stop a recording.
  {
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), {});
    const int record = Control{Action::kToggleRecording}.id();
    const int job = Control{Action::kShowJob, 1}.id();
    CHECK(KeepFocus(screen, 0) == record);
    CHECK(KeepFocus(screen, job) == job);
    CHECK(KeepFocus(screen, record) == record);
    CHECK(KeepFocus(screen, Control{Action::kDelete}.id()) != record);
    CHECK(KeepFocus(screen, Control{Action::kDelete}.id()) != 0);
    CHECK(KeepFocus({}, record) == 0);
  }
  // A button that its own press disables keeps the focus, so it does not jump to the theme list;
  // Tab goes on from there.
  {
    PanelModel model = Recording();
    model.checking = true;
    model.task = Task::kCalibrate;
    for (const auto& [tab, action] : {std::pair{Tab::kHealth, Action::kDoctor},
                                      std::pair{Tab::kSetup, Action::kCalibrate}}) {
      ViewState view;
      view.tab = tab;
      Recorder canvas;
      const Screen screen = Draw(canvas, model, view);
      const Control* pressed = Find(screen, action);
      CHECK(pressed && !pressed->enabled);
      if (!pressed) continue;
      const int id = pressed->id();
      CHECK(KeepFocus(screen, id) == id);
      std::size_t at = 0, before = 0, after = 0;
      while (screen.controls[at].id() != id) ++at;
      for (std::size_t i = 0; i < screen.controls.size(); ++i) {
        if (!screen.controls[i].enabled || !screen.controls[i].focusable) continue;
        if (i < at) before = i;
        if (i > at && after == 0) after = i;
      }
      CHECK(StepFocus(screen, id, true) == screen.controls[before].id());
      // Past the last enabled control it starts again at the first.
      CHECK(StepFocus(screen, id, false) ==
            (after != 0 ? screen.controls[after].id() : Control{Action::kThemeMenu}.id()));
    }
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), {});
    const int theme = Control{Action::kThemeMenu}.id();
    const int first_tab = Control{Action::kSelectTab, 0}.id();
    CHECK(StepFocus(screen, theme, false) == first_tab);
    CHECK(StepFocus(screen, first_tab, true) == theme);
    CHECK(StepFocus(screen, 0, false) == theme && StepFocus(screen, 0, true) == theme);
    CHECK(StepFocus({}, theme, false) == 0);
  }
  // A list row's index never collides with another action's id.
  CHECK((Control{Action::kSelectTab, 100}.id() != Control{Action::kThemeMenu, 0}.id()));
  // Stage words.
  CHECK(StageText({0.41, true, false, false, false}, 1) == "Running 41%");
  CHECK(StageText({0.0, true, false, false, false}, 0) == "Recording");
  CHECK(StageText({0.63, false, false, true, false}, 1) == "Paused at 63%");
  CHECK(StageText({0.2, false, true, false, false}, 2) == "Failed");
  CHECK(JobSummaryText({{{1, false, false, false, true},
                         {1, false, false, false, true},
                         {1, false, false, false, true}}})
            .text == "Ready");
  CHECK(JobSummaryText({}).text == "Waiting");
  // The panel shrinks only on a screen too small for it.
  CHECK(FitScale(1.5f, kPanelSize, 1920, 1040, 16) == 1.5f);
  CHECK(FitScale(2.0f, kPanelSize, 1366, 728, 16) == (728 - 16) / 600.0f);
  CHECK(FitScale(2.0f, kPanelSize, 496, 4000, 16) == (496 - 16) / 360.0f);

  if (g_failures == 0) std::cout << "tray-panel: ok\n";
  return g_failures == 0 ? 0 : 1;
}

// The tray's panel layout over a recording canvas: tabs, controls, overlays, failed stages and
// scaling. No window or drawing library, so it also builds off Windows.
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "panel/panel.hpp"
#include "panel/widgets.hpp"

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

PanelModel Recording() {
  PanelModel model;
  model.version = "9.9.9";
  model.phase = Phase::kRecording;
  model.state = "Recording";
  model.recording = model.job_recording = model.has_job = model.busy = true;
  model.job_id = "2026-12-25_10-30-00.412";
  model.job_name = "Untitled_4";
  model.stages[0].running = true;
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
    CHECK(Find(screen, Action::kRename) && Find(screen, Action::kShowJob) &&
          Find(screen, Action::kOpenFolder));
    CHECK(canvas.Wrote("Untitled_4"));
    PanelModel idle;
    Recorder empty;
    const Screen none = Draw(empty, idle, {});
    CHECK(Find(none, Action::kToggleRecording)->name == "Start recording");
    CHECK(!Find(none, Action::kRename) && !Find(none, Action::kShowJob));
    CHECK(!Find(none, Action::kOpenFolder)->enabled);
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
    PanelModel done = Recording();
    done.phase = Phase::kReady;
    done.recording = done.job_recording = done.busy = false;
    done.stages[0] = {1.0, false, false, false, true};
    Recorder ready;
    const Screen after = Draw(ready, done, view);
    CHECK(Find(after, Action::kDelete)->enabled && !Find(after, Action::kToggleRecording));
  }
  // A failed stage is a cross in the error color, on the capture tab and in the job view.
  {
    PanelModel failed = Recording();
    failed.phase = Phase::kFailed;
    failed.recording = failed.job_recording = false;
    failed.stages = {{{1.0, false, false, false, true}, {0.4, false, true, false, false}, {}}};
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
  // Tabs without protocol support say so and offer nothing that works.
  {
    for (const Tab tab : {Tab::kTrash, Tab::kSetup, Tab::kHealth}) {
      ViewState view;
      view.tab = tab;
      Recorder canvas;
      const Screen screen = Draw(canvas, Recording(), view);
      CHECK(screen.text.find("not available in the tray yet") != std::string::npos);
      for (const auto& control : screen.controls) {
        CHECK(control.action == Action::kSelectTab || control.action == Action::kThemeMenu ||
              (control.action == Action::kUnavailable && !control.enabled));
      }
    }
    ViewState view;
    view.tab = Tab::kHelp;
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), view);
    CHECK(Find(screen, Action::kQuit) && canvas.Wrote("tinto 9.9.9"));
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
  // The dialog grows with its text: a long job name leaves the restore command whole.
  {
    ViewState view;
    const std::string name(120, 'n');
    const std::string body = "\"" + name + "\" goes to the trash. Restore it within 15 days with: "
                             "tinto restore 2026-12-25_10-30-00.412";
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
    CHECK(Find(screen, Action::kShowJob) && Find(screen, Action::kCycleTheme) &&
          Find(screen, Action::kQuit));
    for (const Tab tab : {Tab::kCapture, Tab::kJobs, Tab::kTrash, Tab::kSetup, Tab::kHealth}) {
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
    CHECK(!Find(Draw(c, PanelModel{}, view), Action::kShowJob)->enabled);
  }
  // Closing a drop-down or dialog gives the focus back to the control that opened it.
  {
    ViewState view;
    view.dropdown = ThemeDropdown(Theme::Light, {262, 8, 344, 32});
    CHECK(CloseOverlay(view) == Control{Action::kThemeMenu}.id() && !view.dropdown.open);
    view.dialog = {true, "Delete job?", "body", "Delete", Action::kDelete, true};
    CHECK(CloseOverlay(view) == Control{Action::kDelete}.id() && !view.dialog.open);
    CHECK(CloseOverlay(view) == 0);
  }
  // The record button takes the focus only when a screen opens, never as a stand-in for a
  // control that went away: the next Enter would start or stop a recording.
  {
    Recorder canvas;
    const Screen screen = Draw(canvas, Recording(), {});
    const int record = Control{Action::kToggleRecording}.id();
    const int folder = Control{Action::kOpenFolder}.id();
    CHECK(KeepFocus(screen, 0) == record);
    CHECK(KeepFocus(screen, folder) == folder);
    CHECK(KeepFocus(screen, record) == record);
    CHECK(KeepFocus(screen, Control{Action::kDelete}.id()) != record);
    CHECK(KeepFocus(screen, Control{Action::kDelete}.id()) != 0);
    CHECK(KeepFocus({}, record) == 0);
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

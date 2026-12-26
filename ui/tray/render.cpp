#include "render.hpp"

#include <cmath>

#include "panel/panel.hpp"

namespace tinto::tray {

namespace {

struct State {
  PanelModel model;
  ViewState view;
  int focus = 0;
};

std::vector<client::Column> Wave(float gain, float step) {
  std::vector<client::Column> columns(kWaveColumns);
  for (std::size_t i = 0; i < columns.size(); ++i) {
    const float level = gain * std::fabs(std::sin(i * step) * std::cos(i * 0.073f));
    columns[i] = {-level, level};
  }
  return columns;
}

std::vector<State> Samples(bool dark) {
  PanelModel idle;
  idle.theme = dark ? Theme::Dark : Theme::Light;
  idle.version = TINTO_VERSION;
  idle.state = "No jobs";

  PanelModel recording = idle;
  recording.phase = client::Phase::kRecording;
  recording.state = "Recording";
  recording.clock = "00:18:42";
  recording.recording = recording.job_recording = recording.has_job = recording.busy = true;
  recording.job_id = "2026-12-25_10-30-00.412";
  recording.job_name = "Untitled_4";
  recording.job_when = "Dec 25, 10:30";
  recording.stages[0] = {0.0, true, false, false, false};
  recording.stages[1] = {0.41, true, false, false, false};
  recording.microphone = Wave(0.6f, 0.19f);
  recording.system = Wave(0.25f, 0.41f);

  PanelModel ready = recording;
  ready.phase = client::Phase::kReady;
  ready.state = "Ready";
  ready.recording = ready.job_recording = ready.busy = false;
  ready.job_name = "Weekly sync";
  ready.stages = {{{1.0, false, false, false, true},
                   {1.0, false, false, false, true},
                   {1.0, false, false, false, true}}};
  ready.microphone.clear();
  ready.system.clear();

  PanelModel processing = ready;
  processing.phase = client::Phase::kDiarizing;
  processing.state = "Diarizing";
  processing.busy = true;
  processing.job_name = "A very long meeting name that has to be cut off";
  processing.stages[2] = {0.62, true, false, false, false};

  PanelModel failed = ready;
  failed.phase = client::Phase::kFailed;
  failed.state = "Failed";
  failed.job_name = "Client interview";
  failed.stages = {{{1.0, false, false, false, true}, {0.4, false, true, false, false}, {}}};
  failed.message = "transcribe: the model file is missing; run tinto init to download it";

  PanelModel connecting = idle;
  connecting.state = "Connecting\u2026";

  const auto at = [](Tab tab, bool job_view = false) {
    ViewState view;
    view.tab = tab;
    view.job_view = job_view;
    return view;
  };
  ViewState menu;
  menu.menu = true;
  ViewState list = at(Tab::kCapture);
  list.dropdown = ThemeDropdown(idle.theme, {262, 8, 344, 32});
  ViewState dialog = at(Tab::kJobs, true);
  dialog.dialog = {true, "Delete job?",
                   "\u201CWeekly sync\u201D goes to the trash. Restore it within 15 days with: "
                   "tinto restore 2026-12-25_10-30-00.412",
                   "Delete", Action::kDelete, true};
  ViewState long_dialog = dialog;
  long_dialog.dialog.body =
      "\u201CQuarterly planning with the northern region sales and support teams, second half\u201D "
      "goes to the trash. Restore it within 15 days with: tinto restore 2026-12-25_10-30-00.412";
  const int record = Control{Action::kToggleRecording}.id();

  return {{recording, at(Tab::kCapture), record},
          {idle, at(Tab::kCapture)},
          {processing, at(Tab::kCapture)},
          {failed, at(Tab::kCapture)},
          {ready, at(Tab::kJobs)},
          {recording, at(Tab::kJobs, true)},
          {failed, at(Tab::kJobs, true)},
          {ready, dialog},
          {ready, long_dialog},
          {idle, list},
          {ready, at(Tab::kTrash)},
          {ready, at(Tab::kSetup)},
          {ready, at(Tab::kHealth)},
          {ready, at(Tab::kHelp)},
          {recording, menu},
          {idle, menu},
          {connecting, at(Tab::kCapture)}};
}

}  // namespace

HRESULT RenderScreens(Surface& surface, const std::wstring& directory) {
  for (const bool dark : {false, true}) {
    std::vector<Surface::Cell> cells;
    for (const State& state : Samples(dark)) {
      cells.push_back({PanelSize(state.view), [state](ICanvas& canvas) {
                         DrawPanel(canvas, state.model, state.view, 0, state.focus);
                       }});
    }
    const HRESULT hr = surface.RenderSheet(
        directory + (dark ? L"\\panel-dark.png" : L"\\panel-light.png"), cells, 4, dark);
    if (FAILED(hr)) return hr;
  }
  return S_OK;
}

}  // namespace tinto::tray

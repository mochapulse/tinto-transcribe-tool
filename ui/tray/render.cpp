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
  JobItem now;
  now.id = recording.job_id;
  now.name = recording.job_name;
  now.when = recording.job_when;
  now.stages = recording.stages;
  now.recording = now.busy = true;
  const std::array<client::StageBar, 3> done{{{1.0, false, false, false, true},
                                              {1.0, false, false, false, true},
                                              {1.0, false, false, false, true}}};
  JobItem sync;
  sync.id = "2026-12-24_09-00-00.000";
  sync.name = "Weekly sync";
  sync.when = "Dec 24, 09:00";
  sync.length = "00:47:10";
  sync.stages = done;
  JobItem unnamed = sync;
  unnamed.id = "2026-12-23_16-00-00.000";
  unnamed.name.clear();
  unnamed.when = "Dec 23, 16:00";
  unnamed.length = "01:12:05";
  unnamed.stages[1] = {0.63, false, false, true, false};
  unnamed.stages[2] = {};
  recording.jobs = {now, sync, unnamed};
  recording.viewed = now;
  recording.devices = {"Microphone Array (Realtek(R) Audio)", "USB headset"};
  recording.microphone = Wave(0.6f, 0.19f);
  recording.system = Wave(0.25f, 0.41f);

  PanelModel ready = recording;
  ready.phase = client::Phase::kReady;
  ready.state = "Ready";
  ready.recording = ready.job_recording = ready.busy = false;
  ready.job_name = "Weekly sync";
  ready.stages = done;
  ready.job_id = sync.id;
  ready.jobs = {sync, unnamed};
  ready.viewed = sync;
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
  failed.jobs[0].name = failed.job_name;
  failed.jobs[0].stages = failed.stages;
  failed.viewed = failed.jobs[0];
  failed.message = "transcribe: the model file is missing; run tinto init to download it";

  PanelModel long_error = recording;
  long_error.recording = long_error.job_recording = false;
  long_error.options = {SourceChoice::kSystem, "", false};
  long_error.message =
      "record: cannot open the system audio loopback of the default output device; check that "
      "an output device is enabled in the Windows sound settings, then start the recording "
      "again. The log with the full error is in the tinto data folder under logs.";

  // A message too long for the short banner, over the job view.
  PanelModel long_problem = failed;
  long_problem.message = long_error.message + " " + long_error.message;
  long_problem.has_transcript = true;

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
  dialog.dialog = DeleteDialog("Weekly sync", app::DeleteTarget::kJob);
  ViewState long_dialog = at(Tab::kJobs, true);
  long_dialog.dialog = DeleteDialog(
      "Quarterly planning with the northern region sales and support teams, second half",
      app::DeleteTarget::kTranscript);
  ViewState renaming = at(Tab::kCapture);
  renaming.renaming = true;
  ViewState devices = at(Tab::kCapture);
  devices.dropdown =
      DeviceDropdown(recording.devices, "USB headset", {18, 310, 342, 340});
  // The job list, long and scrolled, and the job view with runs, choices and dialogs.
  PanelModel many = ready;
  for (int i = 0; i < 20; ++i) {
    JobItem job = sync;
    job.id = "2026-12-10_08-00-" + std::to_string(10 + i) + ".000";
    job.name = "Meeting " + std::to_string(i + 1);
    many.jobs.push_back(job);
  }
  ViewState scrolled = at(Tab::kJobs);
  scrolled.scroll = 4;
  PanelModel aligned = ready;
  aligned.viewed.stages[1] = {0.63, false, false, true, false};
  aligned.runs.job_id = aligned.viewed.id;
  aligned.runs.transcribe = {{"2026-12-24_09-10-00.000", "large-v3-turbo"}};
  aligned.runs.diarize = {{"2026-12-24_09-20-00.000", "", "complete", "", "", true, 2, ""}};
  aligned.has_transcript = true;
  aligned.notice = "Aligned: 2 speakers";
  ViewState runs = at(Tab::kJobs, true);
  runs.dropdown = ChoiceDropdown(aligned, Control{Action::kTextRunMenu}.id(), {18, 420, 138, 448});
  ViewState deleting = at(Tab::kJobs, true);
  deleting.dropdown = DeleteDropdown({183, 456, 342, 486});
  ViewState audio = at(Tab::kJobs, true);
  audio.dialog = DeleteDialog("Weekly sync", app::DeleteTarget::kAudio);
  // The trash: entries, one being restored, a long one scrolled, empty and after a restore.
  using tinto::app::DeleteTarget;
  PanelModel trash = ready;
  trash.trash_read = true;
  trash.trash = {{"e1", "2026-12-20_10-00-00.000", DeleteTarget::kJob, "Untitled_1", "", 3},
                 {"e2", sync.id, DeleteTarget::kAudio, "Weekly sync", "", 6},
                 {"e3", "2026-12-23_16-00-00.000", DeleteTarget::kTranscript, "", "", 1},
                 {"e4", sync.id, DeleteTarget::kJob,
                  "Quarterly planning with the northern region sales and support teams", "", 15}};
  trash.restoring = {"e2"};
  PanelModel long_trash = trash;
  long_trash.restoring.clear();
  long_trash.notice = "Restored Weekly sync";
  for (int i = 0; i < 12; ++i) long_trash.trash.push_back(trash.trash[0]);
  PanelModel no_trash = ready;
  no_trash.trash_read = true;
  PanelModel refused = trash;
  refused.restoring.clear();
  refused.message = "restore: job 2026-12-24_09-00-00.000 is not there; restore the whole job first";
  // Setup, health and help in their states.
  app::HealthResult health;
  health.version = TINTO_VERSION;
  health.ready = health.has_profile = health.downloader_available = true;
  health.transcription_built_in = health.diarization_built_in = true;
  health.cores_physical = 8;
  health.ram_gb = 16;
  health.models_total = health.models_ready = 4;
  health.audio = {true, "WASAPI", 2, 1};
  health.data_dir = "C:\\Users\\you\\.tinto";
  health.cuda.reason = "no compatible NVIDIA driver was found";
  health.assets = {{"ggml-silero-v6.2.0.bin", "ready", false},
                   {"diarization/segmentation.onnx", "ready", false},
                   {"diarization/embedding.onnx", "ready", false},
                   {"ggml-large-v3-turbo.bin", "ready", false}};
  PanelModel healthy = ready;
  healthy.health = health;
  healthy.setup_options.verify = true;
  PanelModel calibrating = healthy;
  calibrating.task = Task::kCalibrate;
  calibrating.task_lines = {"calibrate: downloading ggml-large-v3-turbo.bin",
                            "calibrate: measuring large-v3-turbo"};
  PanelModel set_up = healthy;
  set_up.done_task = Task::kSetup;
  set_up.setup = app::SetupResult{};
  set_up.setup->profile.transcription_model = "large-v3-turbo";
  set_up.setup->warnings = {"calibrate: the measured speed is slower than real time"};
  PanelModel cuda = healthy;
  cuda.done_task = Task::kCudaCheck;
  cuda.cuda = app::CudaSetupResult{};
  cuda.cuda->compatible = true;
  cuda.cuda->download_bytes = 671088640;
  cuda.setup_options.clip = "C:\\clips\\a rather long calibration clip name.wav";
  PanelModel setup_failed = healthy;
  setup_failed.done_task = Task::kCalibrate;
  setup_failed.task_error = "calibrate: no candidate could be downloaded; check the network and "
                            "try again";
  PanelModel doctor = healthy;
  doctor.health_detailed = true;
  PanelModel unhealthy = healthy;
  unhealthy.health->ready = unhealthy.health->has_profile = false;
  unhealthy.health->models_ready = 2;
  unhealthy.health->assets[3].label = "missing";
  unhealthy.health_detailed = true;
  PanelModel checking = ready;
  checking.checking = true;
  ViewState cuda_dialog = at(Tab::kSetup);
  cuda_dialog.dialog = CudaDialog(671088640);
  ViewState update_dialog = at(Tab::kHelp);
  update_dialog.dialog = UpdateDialog();
  ViewState banner_open = at(Tab::kJobs, true);
  banner_open.banner_open = true;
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
          {trash, at(Tab::kTrash), Control{Action::kRestore, 0}.id()},
          {long_trash, at(Tab::kTrash)},
          {no_trash, at(Tab::kTrash)},
          {refused, at(Tab::kTrash)},
          {healthy, at(Tab::kSetup), Control{Action::kCalibrate}.id()},
          {calibrating, at(Tab::kSetup)},
          {set_up, at(Tab::kSetup)},
          {cuda, at(Tab::kSetup)},
          {setup_failed, at(Tab::kSetup)},
          {cuda, cuda_dialog},
          {healthy, at(Tab::kHealth)},
          {doctor, at(Tab::kHealth)},
          {unhealthy, at(Tab::kHealth)},
          {checking, at(Tab::kHealth)},
          {ready, at(Tab::kHelp)},
          {recording, at(Tab::kHelp)},
          {ready, update_dialog},
          {recording, menu},
          {idle, menu},
          {connecting, at(Tab::kCapture)},
          {recording, renaming},
          {recording, devices},
          {long_error, at(Tab::kCapture)},
          {long_problem, at(Tab::kJobs, true), Control{Action::kToggleBanner}.id()},
          {long_problem, banner_open},
          {many, at(Tab::kJobs)},
          {many, scrolled},
          {aligned, at(Tab::kJobs, true), Control{Action::kStageAct, 1}.id()},
          {aligned, runs},
          {aligned, deleting},
          {aligned, audio}};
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

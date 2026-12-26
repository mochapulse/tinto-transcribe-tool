// What this computer has, the choices of a setup or calibration, the CUDA add-on and what the
// running task reports.
#include "panel.hpp"
#include "tabs.hpp"

namespace tinto::tray {

namespace {

bool StartsWith(const std::string& text, const char* prefix) { return text.rfind(prefix, 0) == 0; }

std::string FileName(const std::string& path) {
  const auto slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

// The three lines of the machine card, from the last setup and health report.
std::array<std::string, 3> Machine(const PanelModel& model) {
  if (!model.health) return {model.checking ? "Reading this computer\u2026" : "Not checked yet", "", ""};
  const app::HealthResult& health = *model.health;
  if (!health.has_profile) {
    return {"Not set up yet", "Run setup to pick the models for this computer", ""};
  }
  std::string first = std::string(health.cuda.available ? "GPU (CUDA)" : "CPU") + "  \u00B7  " +
                      std::to_string(health.cores_physical) + " cores  \u00B7  " +
                      std::to_string(health.ram_gb) + " GB";
  std::string text, speakers;
  bool pending = false;
  for (const auto& asset : health.assets) {
    const bool waiting = StartsWith(asset.label, "model pending") || asset.label == "missing";
    if (StartsWith(asset.name, "ggml-") && asset.name.find("silero") == std::string::npos) {
      text = asset.name.substr(5, asset.name.rfind('.') - 5) + (waiting ? " (not downloaded)" : "");
    } else if (StartsWith(asset.name, "diarization/")) {
      speakers = "ready";
      pending = pending || waiting;
    }
  }
  if (model.setup && !model.setup->profile.transcription_model.empty() && text.empty()) {
    text = model.setup->profile.transcription_model;
  }
  return {first, "Transcription: " + (text.empty() ? std::string("not chosen yet") : text),
          speakers.empty() ? std::string()
                           : std::string("Speakers: ") + (pending ? "models not downloaded" : "ready")};
}

const char* TaskName(Task task) {
  switch (task) {
    case Task::kSetup: return "Setup";
    case Task::kCalibrate: return "Calibration";
    case Task::kCudaCheck: return "GPU check";
    case Task::kCudaInstall: return "CUDA add-on";
    case Task::kNone: break;
  }
  return "";
}

// What the CUDA report says in a sentence.
std::string CudaText(const app::CudaSetupResult& report) {
  if (report.backend.available) return "The GPU is ready to use.";
  if (CudaInstallable(report)) {
    return "The add-on can be installed: " + MegabytesText(report.download_bytes) + " to download.";
  }
  if (!report.compatibility.empty() && (!report.compatible || !report.installed)) {
    return report.compatibility;
  }
  return report.backend.reason;
}

// The running task with its latest progress, else how the last one ended.
void DrawStatus(Ui& ui, const PanelModel& model, float y) {
  const float x = kLeft, w = kContentWidth;
  float height = 0;
  const auto paragraph = [&](const std::string& text, Tone tone, bool bold = false) {
    if (text.empty()) return;
    height = ui.canvas.TextHeight(text, w, 11, bold) + 4;
    if (y + 16 > ui.bottom) return;
    ui.Note(text, {x, y, x + w, std::min(y + height, ui.bottom)}, {11, bold, Align::kLeft, true},
            tone);
    y += height;
  };
  if (model.task != Task::kNone) {
    paragraph(std::string(TaskName(model.task)) + " is running\u2026", Tone::kAccentText, true);
    for (const auto& line : model.task_lines) paragraph(line, Tone::kMuted);
    paragraph("Quitting the tray stops it.", Tone::kMuted);
    return;
  }
  if (!model.task_error.empty()) {
    paragraph(model.task_error, Tone::kError);
    return;
  }
  if (model.done_task == Task::kNone) return;
  if (model.done_task == Task::kCudaCheck || model.done_task == Task::kCudaInstall) {
    if (model.cuda) paragraph(CudaText(*model.cuda), Tone::kText);
    return;
  }
  if (!model.setup) return;
  const bool clean = model.setup->warnings.empty();
  paragraph(std::string(TaskName(model.done_task)) +
                (clean ? " finished." : " finished with problems."),
            clean ? Tone::kAccentText : Tone::kError, true);
  const std::string& picked = model.setup->profile.transcription_model;
  if (!picked.empty()) paragraph("Transcription model: " + picked, Tone::kText);
  for (const auto& warning : model.setup->warnings) paragraph(warning, Tone::kText);
}

}  // namespace

std::string MegabytesText(std::uint64_t bytes) {
  constexpr std::uint64_t kMegabyte = 1024 * 1024;
  return std::to_string((bytes + kMegabyte - 1) / kMegabyte) + " MB";
}

void DrawSetupTab(Ui& ui, const PanelModel& model) {
  const float x = kLeft, w = kContentWidth;
  float y = kContentTop;
  ui.Caption(x, y, w, "THIS MACHINE");
  y += 22;
  ui.Card({x, y, x + w, y + 62});
  const auto machine = Machine(model);
  ui.Note(machine[0], {x + 12, y + 4, x + w - 12, y + 24}, {12, true}, Tone::kText);
  for (int i = 1; i < 3; ++i) {
    if (machine[i].empty()) continue;  // nothing to read either
    const float top = y + 7 + i * 16.0f;
    ui.Note(machine[i], {x + 12, top, x + w - 12, top + 17}, {11}, Tone::kMuted);
  }
  y += 70;

  const SetupOptions& options = model.setup_options;
  const bool idle = model.task == Task::kNone;
  ui.Toggle(x, y, w, "Download the model later (lazy)", options.lazy, Action::kToggleLazy, 0, idle);
  y += 28;
  ui.Toggle(x, y, w, "Verify real speed", options.verify, Action::kToggleVerify, 0, idle);
  y += 28;
  ui.Toggle(x, y, w, "Skip model download (setup only)", options.skip_models,
            Action::kToggleSkipModels, 0, idle);
  y += 28;
  ui.Toggle(x, y, w,
            options.clip.empty() ? std::string("Use my own calibration clip (WAV)")
                                 : "Clip: " + FileName(options.clip),
            !options.clip.empty(), Action::kToggleClip, 0, idle);
  y += 34;

  const float half = (w - 6) / 2;
  ui.Button({x, y, x + half, y + 30}, "Calibrate", std::nullopt, Action::kCalibrate,
            ButtonKind::kPrimary, idle);
  ui.Button({x + half + 6, y, x + w, y + 30}, "Run setup", Icon::kGear, Action::kRunSetup,
            ButtonKind::kPlain, idle);
  y += 36;
  const bool ready = (model.cuda && model.cuda->backend.available) ||
                     (model.health && model.health->cuda.available);
  ui.Button({x, y, x + w, y + 30}, ready ? "GPU (CUDA) ready" : "Install CUDA add-on (GPU)",
            ready ? std::optional<Icon>(Icon::kCheck) : std::nullopt, Action::kCuda,
            ButtonKind::kPlain, idle && !ready);
  DrawStatus(ui, model, y + 38);
}

}  // namespace tinto::tray

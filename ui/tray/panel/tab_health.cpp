// The health report in short, and doctor's detail under it.
#include <algorithm>
#include <cmath>
#include <vector>

#include "tabs.hpp"

namespace tinto::tray {

namespace {

// The answer in one line, never told by color alone.
void Banner(Ui& ui, const PanelModel& model, float y) {
  const float x = kLeft, w = kContentWidth;
  std::string text = "Not checked yet";
  bool good = false, bad = false;
  if (model.health) {
    const app::HealthResult& health = *model.health;
    good = health.ready;
    bad = !health.ready;
    // A report that could not be built has only its error.
    text = health.ready                      ? "Ready to record"
           : health.outcome.message.empty() ? "Setup is incomplete"
                                             : health.outcome.message;
  } else if (model.checking) {
    text = "Checking\u2026";
  }
  ui.canvas.Fill({x, y, x + w, y + 40}, 8, good ? Tone::kAccent : Tone::kSubtle,
                 good ? 0.16f : 0.55f);
  if (bad) ui.canvas.Stroke({x, y, x + w, y + 40}, 8, Tone::kError);
  if (good || bad) {
    ui.Glyph(good ? Icon::kCheck : Icon::kCross, {x + 8, y, x + 36, y + 40}, 14,
             good ? Tone::kAccentText : Tone::kError);
  }
  ui.Note(text, {x + (good || bad ? 42.0f : 12.0f), y + 2, x + w - 8, y + 38},
          {13, true, Align::kLeft, false}, Tone::kText);
}

std::vector<std::array<std::string, 2>> Summary(const app::HealthResult& health) {
  std::string models = std::to_string(health.models_ready) + " of " +
                       std::to_string(health.models_total) + " ready";
  if (health.models_pending > 0) {
    models += ", " + std::to_string(health.models_pending) + " pending";
  }
  const std::string audio =
      !health.audio.enumerated
          ? std::string("Not available")
          : health.audio.backend + " \u00B7 " + std::to_string(health.audio.inputs) + " in, " +
                std::to_string(health.audio.outputs) + " out";
  return {{"Profile", health.has_profile ? "Present" : "Missing"},
          {"Models", models},
          {"Audio", audio},
          {"Downloader", health.downloader_available ? "Available" : "Missing"},
          {"Worker", health.worker_running ? "Running" : "Idle"},
          {"CUDA", health.cuda.available ? "Available" : "Not available"}};
}

std::vector<std::string> Details(const app::HealthResult& health) {
  std::vector<std::string> lines;
  for (const auto& asset : health.assets) lines.push_back(asset.name + " \u00B7 " + asset.label);
  lines.push_back(std::string("Transcription engine: ") +
                  (health.transcription_built_in ? "built in" : "not built in"));
  lines.push_back(std::string("Speaker engine: ") +
                  (health.diarization_built_in ? "built in" : "not built in"));
  if (!health.cuda.available) lines.push_back("CUDA: " + health.cuda.reason);
  lines.push_back("Data: " + health.data_dir);
  lines.push_back("tinto " + health.version);
  return lines;
}

}  // namespace

void DrawHealthTab(Ui& ui, const PanelModel& model) {
  const float x = kLeft, w = kContentWidth;
  float y = kContentTop;
  Banner(ui, model, y);
  y += 46;
  const bool report = model.health && !model.health->version.empty();
  if (report) {
    for (const auto& row : Summary(*model.health)) {
      ui.Note(row[0], {x + 4, y, x + 100, y + 24}, {12}, Tone::kMuted);
      ui.Note(row[1], {x + 100, y, x + w - 4, y + 24}, {12, false, Align::kRight}, Tone::kText);
      ui.Line(x, y + 24, x + w);
      y += 26;
    }
    y += 6;
  }
  const float half = (w - 6) / 2;
  ui.Button({x, y, x + half, y + 30}, "Check again", Icon::kHealth, Action::kCheckHealth,
            ButtonKind::kPlain, !model.checking);
  ui.Button({x + half + 6, y, x + w, y + 30}, "Run doctor", std::nullopt, Action::kDoctor,
            ButtonKind::kPrimary, !model.checking);
  y += 38;
  if (model.checking) {
    if (model.health) {
      ui.Note("Checking\u2026", {x, y, x + w, y + 18}, {11}, Tone::kAccentText);
    }
    return;
  }
  if (!report || !model.health_detailed || y + 29 > ui.bottom) return;
  const auto lines = Details(*model.health);
  // A line too long for the box, such as the data folder, wraps.
  const float room = std::min(ui.bottom, 594.0f) - y - 12;
  std::vector<float> heights;
  float used = 0;
  for (const auto& line : lines) {
    const float height = std::ceil(std::max(17.0f, ui.canvas.TextHeight(line, w - 16, 11, false)));
    if (used + height > room) break;
    heights.push_back(height);
    used += height;
  }
  ui.canvas.Fill({x, y, x + w, y + used + 12}, 8, Tone::kCanvas);
  float top = y + 6;
  for (std::size_t i = 0; i < heights.size(); ++i) {
    ui.Note(lines[i], {x + 10, top, x + w - 6, top + heights[i]}, {11, false, Align::kLeft, true},
            Tone::kMuted);
    top += heights[i];
  }
}

}  // namespace tinto::tray

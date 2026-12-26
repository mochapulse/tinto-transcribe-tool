// The layout of setup. Every control is disabled until `tinto serve` can run it for the tray.
#include "tabs.hpp"

namespace tinto::tray {

void DrawSetupTab(Ui& ui, const PanelModel&) {
  const float x = kLeft, w = kContentWidth;
  float y = kContentTop;
  ui.Caption(x, y, w, "THIS MACHINE");
  y += 22;
  ui.Card({x, y, x + w, y + 62});
  ui.Note("Setup is not available in the tray yet.", {x + 12, y + 6, x + w - 12, y + 30},
          {13, true}, Tone::kText);
  ui.Note("Run tinto init or tinto calibrate in a terminal.",
          {x + 12, y + 32, x + w - 12, y + 54}, {11}, Tone::kMuted);
  y += 72;
  static const char* const kOptions[] = {
      "Download the model later (lazy)", "Verify real speed", "Skip model download (setup only)",
      "Use my own calibration clip (WAV)"};
  for (int i = 0; i < 4; ++i) {
    ui.Toggle(x, y, w, kOptions[i], false, Action::kUnavailable, i, false);
    y += 30;
  }
  y += 6;
  const float half = (w - 6) / 2;
  ui.Button({x, y, x + half, y + 30}, "Calibrate", std::nullopt, Action::kUnavailable,
            ButtonKind::kPrimary, false, 4);
  ui.Button({x + half + 6, y, x + w, y + 30}, "Run setup", Icon::kGear, Action::kUnavailable,
            ButtonKind::kPlain, false, 5);
  y += 36;
  ui.Button({x, y, x + w, y + 30}, "Install CUDA add-on (GPU)", std::nullopt, Action::kUnavailable,
            ButtonKind::kPlain, false, 6);
}

}  // namespace tinto::tray

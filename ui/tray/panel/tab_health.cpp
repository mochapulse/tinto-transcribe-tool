#include "tabs.hpp"

namespace tinto::tray {

void DrawHealthTab(Ui& ui, const PanelModel&) {
  const float x = kLeft, w = kContentWidth, y = kContentTop;
  ui.Card({x, y, x + w, y + 70});
  ui.Note("Health checks are not available in the tray yet.", {x + 12, y + 6, x + w - 12, y + 40},
          {13, true, Align::kLeft, true}, Tone::kText);
  ui.Note("Run tinto health or tinto doctor in a terminal.", {x + 12, y + 42, x + w - 12, y + 62},
          {11}, Tone::kMuted);
  const float half = (w - 6) / 2;
  ui.Button({x, y + 80, x + half, y + 110}, "Check again", Icon::kHealth, Action::kUnavailable,
            ButtonKind::kPlain, false, 0);
  ui.Button({x + half + 6, y + 80, x + w, y + 110}, "Run doctor", std::nullopt,
            Action::kUnavailable, ButtonKind::kPrimary, false, 1);
}

}  // namespace tinto::tray

#include "tabs.hpp"

namespace tinto::tray {

void DrawTrashTab(Ui& ui, const PanelModel&) {
  const float x = kLeft, w = kContentWidth, y = kContentTop;
  ui.Note("Kept for 15 days, then removed for good.", {x, y, x + w, y + 18}, {11}, Tone::kMuted);
  ui.Card({x, y + 26, x + w, y + 110});
  ui.Note("The trash list is not available in the tray yet.",
          {x + 12, y + 32, x + w - 12, y + 68}, {13, true, Align::kLeft, true}, Tone::kText);
  ui.Note("Restore from a terminal: tinto restore <id>", {x + 12, y + 76, x + w - 12, y + 100},
          {11}, Tone::kMuted);
}

}  // namespace tinto::tray

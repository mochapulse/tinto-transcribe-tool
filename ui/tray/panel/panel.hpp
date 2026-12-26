// The panel: header, icon tabs, one file per tab and the right-click menu.
#pragma once

#include "canvas.hpp"
#include "model.hpp"

namespace tinto::tray {

inline constexpr Size kPanelSize{360, 600};
inline constexpr Size kMenuSize{260, 392};

Size PanelSize(const ViewState& view);
// Draws the panel (or menu) and returns its controls. `hover` and `focus` are Control::id values,
// 0 for none.
Screen DrawPanel(ICanvas& canvas, const PanelModel& model, const ViewState& view, int hover,
                 int focus);
Dropdown ThemeDropdown(Theme theme, Rect anchor);
// Pixels per DIP: the monitor's scale, shrunk so that the panel fits the work area less a margin.
float FitScale(float monitor_scale, Size panel, float work_width, float work_height, float margin);

}  // namespace tinto::tray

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
// The default microphone and the inputs, with `current` checked.
Dropdown DeviceDropdown(const std::vector<std::string>& devices, const std::string& current,
                        Rect anchor);
// The `record` request for the chosen options.
app::RecordRequest MakeRecordRequest(const RecordOptions& options);
// False for a blank or unchanged name: the previous one is kept.
bool IsNewName(const std::string& previous, const std::string& typed);
// Closes the open drop-down or dialog and returns the id of the control that opened it, which gets
// the focus back; 0 when nothing was open.
int CloseOverlay(ViewState& view);
// The control to focus: `wanted` while it can be pressed. With none wanted (a screen that opens)
// the record button, else the first. A wanted control that is gone never falls back to the record
// button.
int KeepFocus(const Screen& screen, int wanted);
// Pixels per DIP: the monitor's scale, shrunk so that the panel fits the work area less a margin.
float FitScale(float monitor_scale, Size panel, float work_width, float work_height, float margin);

}  // namespace tinto::tray

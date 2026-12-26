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
// What a stage's button does in the job view; kNone has no button.
enum class StageAction { kNone, kStop, kStart, kResume, kRunAgain };
StageAction StageActionFor(const JobItem& job, int stage);
// The `start` or `resume` request for a stage with the chosen options.
app::StageRequest MakeStageRequest(const std::string& job_id, app::Stage stage,
                                   const StageOptions& options);
// The list of the menu whose Control id is `opener`, under `anchor`.
Dropdown ChoiceDropdown(const PanelModel& model, int opener, Rect anchor);
// Applies the item of such a list.
void Choose(PanelModel& model, const Dropdown& list, int item);
// What can be deleted; a choice is kAskDelete with the app::DeleteTarget as arg.
Dropdown DeleteDropdown(Rect anchor);
// The confirmation that names what goes to the trash.
Dialog DeleteDialog(const std::string& label, app::DeleteTarget target);
// True when a CUDA report offers a download for this computer.
bool CudaInstallable(const app::CudaSetupResult& report);
// The confirmation before the download, which names its size.
Dialog CudaDialog(std::uint64_t bytes);
// Why tinto cannot be updated now, or an empty string: the installer refuses while tinto runs
// anything, and a recording must never be at risk.
std::string UpdateBlocker(const PanelModel& model);
Dialog UpdateDialog();
// The job list's first row after scrolling `rows` (negative is up).
int ScrolledTo(const Screen& screen, int rows);
// When the keyboard would leave the shown rows from the first or last one and there are more,
// scrolls one row and moves `focus` to the row that comes into view.
bool ScrollFocus(const Screen& screen, bool back, ViewState& view, int& focus);
// Closes the open drop-down or dialog and returns the id of the control that opened it, which gets
// the focus back; 0 when nothing was open.
int CloseOverlay(ViewState& view);
// The control to focus: `wanted` while it is shown, also when disabled (it ignores presses), so
// that a button does not lose the focus to its own action. With none wanted (a screen that opens)
// the record button, else the first. A wanted control that is gone never falls back to the record
// button.
int KeepFocus(const Screen& screen, int wanted);
// The next control that can be pressed after `from` (before it with `back`), wrapping around. From
// none, or one that is not shown, the first; 0 when there is none.
int StepFocus(const Screen& screen, int from, bool back);
// Pixels per DIP: the monitor's scale, shrunk so that the panel fits the work area less a margin.
float FitScale(float monitor_scale, Size panel, float work_width, float work_height, float margin);

}  // namespace tinto::tray

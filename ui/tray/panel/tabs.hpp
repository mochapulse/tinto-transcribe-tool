// Each tab draws below the tab bar, from kContentTop down.
#pragma once

#include <utility>

#include "model.hpp"
#include "widgets.hpp"

namespace tinto::tray {

inline constexpr float kLeft = 18;
inline constexpr float kContentWidth = 324;
inline constexpr float kContentTop = 98;

void DrawCaptureTab(Ui& ui, const PanelModel& model);
void DrawJobsTab(Ui& ui, const PanelModel& model, int scroll);
void DrawJobView(Ui& ui, const PanelModel& model);
void DrawTrashTab(Ui& ui, const PanelModel& model, int scroll);
void DrawSetupTab(Ui& ui, const PanelModel& model);
void DrawHealthTab(Ui& ui, const PanelModel& model);
void DrawHelpTab(Ui& ui, const PanelModel& model);
void DrawMenu(Ui& ui, const PanelModel& model);

// "640 MB", rounded up.
std::string MegabytesText(std::uint64_t bytes);
// The text of a stage option field and of a run ID.
std::string ChoiceText(const StageOptions& options, Action menu, int arg);
std::string RunLabel(const std::string& run_id);

// The rows of a list of `total` that fit from `top` down, `pitch` apart, starting at `scroll`.
// Records them in the screen and, when not all fit, draws the range and the two page buttons on
// the line at `y`. Returns the first row and how many to draw.
std::pair<int, int> ListPage(Ui& ui, int total, int scroll, float y, float top, float pitch);

// The card of the job at `index` in the list, which opens its view. Returns the next y.
float JobCard(Ui& ui, const PanelModel& model, int index, float y);
// The job's name, its rename button and the place where it is edited, from `left` up to `limit`.
void JobName(Ui& ui, const std::string& name, float left, float top, float limit, int size);
// False while the capture or its job is finishing; the menu still offers a new recording.
bool CaptureEnabled(client::Phase phase);
bool Stoppable(client::Phase phase);

}  // namespace tinto::tray

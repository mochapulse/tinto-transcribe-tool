// Each tab draws below the tab bar, from kContentTop down.
#pragma once

#include "model.hpp"
#include "widgets.hpp"

namespace tinto::tray {

inline constexpr float kLeft = 18;
inline constexpr float kContentWidth = 324;
inline constexpr float kContentTop = 98;

void DrawCaptureTab(Ui& ui, const PanelModel& model);
void DrawJobsTab(Ui& ui, const PanelModel& model);
void DrawJobView(Ui& ui, const PanelModel& model);
void DrawTrashTab(Ui& ui, const PanelModel& model);
void DrawSetupTab(Ui& ui, const PanelModel& model);
void DrawHealthTab(Ui& ui, const PanelModel& model);
void DrawHelpTab(Ui& ui, const PanelModel& model);
void DrawMenu(Ui& ui, const PanelModel& model);

// The card of the shown job, which opens its view. Returns the next y.
float JobCard(Ui& ui, const PanelModel& model, float y);
// False while the capture or its job is finishing; the menu still offers a new recording.
bool CaptureEnabled(client::Phase phase);
bool Stoppable(client::Phase phase);

}  // namespace tinto::tray

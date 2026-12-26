// `tinto-tray --render`: every screen with fixed sample states, for review without a recording.
#pragma once

#include <string>

#include "canvas_d2d.hpp"

namespace tinto::tray {

// Writes panel-light.png and panel-dark.png into `directory`.
HRESULT RenderScreens(Surface& surface, const std::wstring& directory);

}  // namespace tinto::tray

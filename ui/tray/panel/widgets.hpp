// The shared widgets, written over ICanvas. A widget draws itself and, when it can be pressed,
// adds a Control to the screen.
#pragma once

#include <optional>
#include <string>

#include "canvas.hpp"
#include "model.hpp"

namespace tinto::tray {

enum class ButtonKind { kPlain, kPrimary, kDestructive };

struct StageSummary {
  std::string text;
  bool failed = false;
};

// "Pending", "Recording", "Running 41%", "Paused at 63%", "Complete" or "Failed".
std::string StageText(const client::StageBar& stage, int index);
// One line for a job card: what runs, else what failed or is paused, else "Ready" or "Waiting".
StageSummary JobSummaryText(const std::array<client::StageBar, 3>& stages);

class Ui {
 public:
  Ui(ICanvas& canvas, Screen& screen, int hover, int focus, bool high_contrast)
      : canvas(canvas), screen(screen), hover_(hover), focus_(focus), high_contrast_(high_contrast) {}

  ICanvas& canvas;
  Screen& screen;
  float bottom = 1e6f;  // what would be drawn below this is left out by the tabs

  // Registers a control and paints its hover wash and keyboard focus ring; call it after drawing.
  void Add(Control control);
  // Text that is also read by assistive technology.
  void Note(const std::string& text, Rect box, TextStyle style, Tone tone);
  void Glyph(Icon icon, Rect box, int size, Tone tone);

  void Line(float left, float top, float right);
  void Card(Rect box, float alpha = 0.55f);
  void Caption(float x, float y, float width, const std::string& text);
  void Button(Rect box, const std::string& label, std::optional<Icon> icon, Action action,
              ButtonKind kind = ButtonKind::kPlain, bool enabled = true, int arg = 0);
  void IconButton(Rect box, Icon icon, const std::string& name, Action action, bool enabled = true,
                  int arg = 0);
  void Toggle(float x, float y, float width, const std::string& label, bool value, Action action,
              int arg, bool enabled);
  // A field that opens a drop-down, with an optional label before the value. `name` is what
  // assistive technology reads.
  void Select(Rect box, const std::string& label, const std::string& value,
              const std::string& name, Action action, bool enabled = true, int arg = 0);
  // One of three choices; a choice is `action` with its index as arg. `group` names the set.
  void Segmented(Rect box, const std::array<const char*, 3>& labels, int selected, Action action,
                 const std::string& group);
  void Progress(Rect box, float fraction, Tone tone);
  void Wave(Rect box, const PanelModel& model);
  // A failed stage is a cross, never only a color.
  void StageDot(float x, float y, const client::StageBar& stage);
  void StageBars(float x, float y, float width, const PanelModel& model);

  // Overlays. They replace the controls under them, so draw them last.
  void DrawDropdown(const Dropdown& dropdown, Size panel);
  void DrawDialog(const Dialog& dialog, Size panel);

 private:
  int hover_;
  int focus_;
  bool high_contrast_;
};

}  // namespace tinto::tray

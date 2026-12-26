// The drawing calls the panel layout is written over: rectangle, circle, text and icon, in DIPs
// with semantic colors. Each platform implements them once (canvas_d2d.cpp on Windows). Nothing
// in ui/tray/panel/ may include a platform header.
#pragma once

#include <string>

namespace tinto::tray {

struct Rect {
  float left = 0, top = 0, right = 0, bottom = 0;
};

struct Size {
  float width = 0, height = 0;
};

// What a color is for; the canvas picks it from the palette and the theme.
enum class Tone {
  kSurface,
  kSubtle,
  kCanvas,
  kBorder,
  kBorderStrong,
  kText,
  kMuted,
  kDisabled,
  kAccent,
  kOnAccent,
  kAccentText,
  kMark,  // small accent indicators: underline, bars, dots, waveform
  kRing,
  kError,
  kOnError,
  kShadow,
};

enum class Align { kLeft, kCenter, kRight };

struct TextStyle {
  int size = 12;
  bool bold = false;
  Align align = Align::kLeft;
  bool wrap = false;  // else one line, cut with an ellipsis
};

// kWave and kRecord are composed from the other calls by Ui::Glyph; a canvas never receives them.
enum class Icon {
  kWave,
  kRecord,
  kMark,  // the tinto brand mark, in its own colors
  kCross,  // a failed stage
  kStop,
  kPlay,
  kFolder,
  kEdit,
  kList,
  kTrash,
  kGear,
  kHealth,
  kHelp,
  kTheme,
  kPower,
  kBack,
  kChevronRight,
  kChevronDown,
  kCheck,
  kDoc,
  kPeople,
  kSliders,
  kChevronUp,
  kCopy,
  kLink,
  kUndo,
};

class ICanvas {
 public:
  // A rounded rectangle; radius 0 gives square corners.
  virtual void Fill(Rect box, float radius, Tone tone, float alpha = 1.0f) = 0;
  virtual void Stroke(Rect box, float radius, Tone tone, float width = 1.0f) = 0;
  // Filled when `stroke` is 0, else a ring of that width.
  virtual void Circle(float x, float y, float radius, Tone tone, float stroke = 0.0f) = 0;
  // UTF-8, vertically centered in `box` and clipped to it.
  virtual void Text(const std::string& text, Rect box, TextStyle style, Tone tone) = 0;
  virtual float TextWidth(const std::string& text, int size, bool bold) = 0;
  // The height of `text` wrapped to `width`.
  virtual float TextHeight(const std::string& text, float width, int size, bool bold) = 0;
  // Centered in `box`, `size` high.
  virtual void Glyph(Icon icon, Rect box, int size, Tone tone) = 0;

 protected:
  ~ICanvas() = default;
};

}  // namespace tinto::tray

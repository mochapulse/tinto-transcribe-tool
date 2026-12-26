#include "widgets.hpp"

#include <algorithm>
#include <cmath>

namespace tinto::tray {

namespace {

std::string Percent(double fraction) {
  return std::to_string(static_cast<int>(fraction * 100)) + "%";
}

const char* const kStageNames[] = {"Record", "Transcribe", "Speakers"};

}  // namespace

std::string StageText(const client::StageBar& stage, int index) {
  if (stage.failed) return "Failed";
  if (stage.paused) return "Paused at " + Percent(stage.fraction);
  if (stage.complete) return "Complete";
  if (!stage.running) return "Pending";
  return index == 0 ? std::string("Recording") : "Running " + Percent(stage.fraction);
}

StageSummary JobSummaryText(const std::array<client::StageBar, 3>& stages) {
  for (int i = 0; i < 3; ++i) {
    if (!stages[i].running) continue;
    return {i == 0 ? std::string("Recording")
                   : std::string(kStageNames[i]) + " " + Percent(stages[i].fraction),
            false};
  }
  for (int i = 0; i < 3; ++i) {
    if (stages[i].failed) return {std::string(kStageNames[i]) + " failed", true};
  }
  for (int i = 0; i < 3; ++i) {
    if (stages[i].paused) return {std::string(kStageNames[i]) + " paused", false};
  }
  return {stages[2].complete ? "Ready" : "Waiting", false};
}

void Ui::Add(Control control) {
  const Rect& box = control.box;
  const int id = control.id();
  if (hover_ == id && control.enabled && control.focusable) {
    canvas.Fill(box, control.radius, Tone::kMuted, 0.14f);
  }
  if (focus_ == id) {
    canvas.Stroke({box.left - 2, box.top - 2, box.right + 2, box.bottom + 2}, control.radius + 2,
                  Tone::kRing, 2);
  }
  screen.controls.push_back(std::move(control));
}

void Ui::Note(const std::string& text, Rect box, TextStyle style, Tone tone) {
  canvas.Text(text, box, style, tone);
  if (!screen.text.empty()) screen.text += ". ";
  screen.text += text;
}

// The icon font has neither a sound wave nor a record dot.
void Ui::Glyph(Icon icon, Rect box, int size, Tone tone) {
  const float x = (box.left + box.right) / 2, y = (box.top + box.bottom) / 2;
  const float n = static_cast<float>(size);
  if (icon == Icon::kWave) {
    static constexpr float kHeights[] = {0.35f, 0.75f, 1.15f, 0.6f, 0.9f, 0.3f};
    const float step = n * 0.21f, bar = n * 0.11f;
    for (int i = 0; i < 6; ++i) {
      const float left = x - step * 3 + step * i + (step - bar) / 2, half = n * kHeights[i] / 2;
      canvas.Fill({left, y - half, left + bar, y + half}, bar / 2, tone);
    }
  } else if (icon == Icon::kRecord) {
    canvas.Circle(x, y, n * 0.55f, tone, n * 0.1f);
    canvas.Circle(x, y, n * 0.28f, tone);
  } else {
    canvas.Glyph(icon, box, size, tone);
  }
}

void Ui::Line(float left, float top, float right) {
  canvas.Fill({left, top, right, top + 1}, 0, Tone::kBorder);
}

void Ui::Card(Rect box, float alpha) {
  canvas.Fill(box, 8, Tone::kSubtle, alpha);
  if (high_contrast_) canvas.Stroke(box, 8, Tone::kBorder);
}

void Ui::Caption(float x, float y, float width, const std::string& text) {
  Note(text, {x, y, x + width, y + 18}, {10, true}, Tone::kAccentText);
}

void Ui::Button(Rect box, const std::string& label, std::optional<Icon> icon, Action action,
                ButtonKind kind, bool enabled, int arg) {
  Tone ink = enabled ? Tone::kText : Tone::kDisabled;
  if (kind == ButtonKind::kDestructive && enabled) {
    canvas.Fill(box, 7, Tone::kError);
    ink = Tone::kOnError;
  } else if (kind == ButtonKind::kPrimary && enabled) {
    canvas.Fill(box, 7, Tone::kAccent);
    ink = Tone::kOnAccent;
  } else {
    canvas.Fill(box, 7, Tone::kSubtle);
    canvas.Stroke(box, 7, Tone::kBorder);
  }
  if (icon) {
    const float width = canvas.TextWidth(label, 12, true) + 21;
    const float x = box.left + std::max(6.0f, (box.right - box.left - width) / 2);
    Glyph(*icon, {x, box.top, x + 16, box.bottom}, 12, ink);
    canvas.Text(label, {x + 21, box.top, box.right - 4, box.bottom}, {12, true}, ink);
  } else {
    canvas.Text(label, box, {12, true, Align::kCenter}, ink);
  }
  Add({action, arg, box, 7, label, enabled});
}

void Ui::IconButton(Rect box, Icon icon, const std::string& name, Action action, bool enabled,
                    int arg) {
  Glyph(icon, box, 14, enabled ? Tone::kText : Tone::kDisabled);
  Add({action, arg, box, 6, name, enabled});
}

void Ui::Toggle(float x, float y, float width, const std::string& label, bool value, Action action,
                int arg, bool enabled) {
  canvas.Text(label, {x, y, x + width - 44, y + 28}, {12}, enabled ? Tone::kText : Tone::kDisabled);
  const Rect track = {x + width - 34, y + 5, x + width, y + 23};
  if (value && enabled) {
    canvas.Fill(track, 9, Tone::kAccent);
  } else {
    canvas.Fill(track, 9, Tone::kSubtle);
    canvas.Stroke(track, 9, Tone::kBorderStrong);
  }
  canvas.Circle(value ? track.right - 9 : track.left + 9, y + 14, 6,
                !enabled ? Tone::kBorderStrong
                : value  ? Tone::kOnAccent
                         : Tone::kMuted);
  Add({action, arg, {x - 4, y, x + width + 4, y + 28}, 6, label + (value ? ", on" : ", off"),
       enabled});
}

void Ui::Select(Rect box, const std::string& label, const std::string& value,
                const std::string& name, Action action, bool enabled, int arg) {
  canvas.Fill(box, 7, Tone::kSurface);
  canvas.Stroke(box, 7, Tone::kBorder);
  float left = box.left + 9;
  if (!label.empty()) {
    canvas.Text(label, {left, box.top, box.right - 20, box.bottom}, {11},
                enabled ? Tone::kMuted : Tone::kDisabled);
    left += canvas.TextWidth(label, 11, false) + 8;
  }
  canvas.Text(value, {left, box.top, box.right - 24, box.bottom}, {12},
              !enabled        ? Tone::kDisabled
              : label.empty() ? Tone::kMuted
                              : Tone::kText);
  Glyph(Icon::kChevronDown, {box.right - 22, box.top, box.right - 4, box.bottom}, 9,
        enabled ? Tone::kMuted : Tone::kDisabled);
  Add({action, arg, box, 7, name, enabled});
}

void Ui::Segmented(Rect box, const std::array<const char*, 3>& labels, int selected, Action action,
                   const std::string& group) {
  canvas.Fill(box, 8, Tone::kSubtle);
  if (high_contrast_) canvas.Stroke(box, 8, Tone::kBorder);
  const float width = (box.right - box.left) / 3;
  for (int i = 0; i < 3; ++i) {
    const Rect part = {box.left + i * width + 2, box.top + 2, box.left + (i + 1) * width - 2,
                       box.bottom - 2};
    const bool on = i == selected;
    if (on) canvas.Fill(part, 7, Tone::kAccent);
    canvas.Text(labels[i], part, {12, on, Align::kCenter}, on ? Tone::kOnAccent : Tone::kMuted);
    Add({action, i, part, 7, group + ": " + labels[i] + (on ? ", selected" : "")});
  }
}

void Ui::Progress(Rect box, float fraction, Tone tone) {
  const float radius = (box.bottom - box.top) / 2;
  canvas.Fill(box, radius, Tone::kSubtle);
  if (high_contrast_) canvas.Stroke(box, radius, Tone::kBorder);
  if (fraction > 0) {
    canvas.Fill({box.left, box.top, box.left + (box.right - box.left) * std::min(fraction, 1.0f),
                 box.bottom},
                radius, tone);
  }
}

// One bar per column from the smallest to the largest sample, the microphone beside the system
// audio. The square root lifts quiet speech so that it stays visible.
void Ui::Wave(Rect box, const PanelModel& model) {
  const float middle = (box.top + box.bottom) / 2;
  const float half = (box.bottom - box.top) / 2;
  const float pitch = (box.right - box.left) / kWaveColumns;
  const auto draw = [&](const std::vector<client::Column>& columns, Tone tone, float offset) {
    const auto scale = [half](float v) { return half * std::sqrt(std::min(std::fabs(v), 1.0f)); };
    for (std::size_t i = 0; i < kWaveColumns; ++i) {
      const client::Column column = i < columns.size() ? columns[i] : client::Column{};
      const float x = box.left + i * pitch + offset;
      canvas.Fill({x, middle - std::max(scale(column.high), 0.65f), x + 1.3f,
                   middle + std::max(scale(column.low), 0.65f)},
                  0.65f, tone);
    }
  };
  draw(model.microphone, Tone::kMark, 0.0f);
  draw(model.system, Tone::kMuted, 1.45f);
}

void Ui::StageDot(float x, float y, const client::StageBar& stage) {
  if (stage.failed) {
    Glyph(Icon::kCross, {x - 5, y - 5, x + 5, y + 5}, 8, Tone::kError);
    return;
  }
  canvas.Circle(x, y, 3.5f,
                stage.complete                  ? Tone::kMark
                : stage.running || stage.paused ? Tone::kMuted
                                                : Tone::kBorderStrong);
}

void Ui::StageBars(float x, float y, float width, const PanelModel& model) {
  const float span = (width - 16) / 3;
  for (int i = 0; i < 3; ++i) {
    const client::StageBar& stage = model.stages[i];
    const float left = x + i * (span + 8);
    const float done = i == 0 && stage.running ? 1.0f : static_cast<float>(stage.fraction);
    Progress({left, y, left + span, y + 5}, done,
             stage.failed   ? Tone::kError
             : stage.paused ? Tone::kMuted
                            : Tone::kMark);
    std::string label = kStageNames[i];
    float text = left;
    if (stage.failed) {
      label += " failed";
      Glyph(Icon::kCross, {left, y + 8, left + 8, y + 26}, 8, Tone::kError);
      text += 12;
    } else if (stage.paused) {
      label += " paused";
    } else if (i > 0 && stage.running) {
      label += " " + Percent(stage.fraction);
    }
    canvas.Text(label, {text, y + 8, left + span, y + 26}, {11},
                stage.failed ? Tone::kError : Tone::kMuted);
  }
}

void Ui::DrawDropdown(const Dropdown& dropdown, Size panel) {
  screen.controls.clear();
  const float width = dropdown.width;
  const float height = 32.0f * dropdown.items.size() + 12;
  const float left = std::max(6.0f, std::min(dropdown.anchor.right - width,
                                             panel.width - width - 6));
  float top = dropdown.anchor.bottom + 4;
  if (top + height > panel.height - 6) top = std::max(6.0f, dropdown.anchor.top - height - 4);
  Control outside{Action::kDismiss, 0, {0, 0, panel.width, panel.height}, 0, "Close the list"};
  outside.focusable = false;
  screen.controls.push_back(outside);

  canvas.Fill({left + 2, top + 4, left + width + 2, top + height + 4}, 10, Tone::kShadow, 0.2f);
  canvas.Fill({left, top, left + width, top + height}, 10, Tone::kSurface);
  canvas.Stroke({left, top, left + width, top + height}, 10, Tone::kBorderStrong);
  for (int i = 0; i < static_cast<int>(dropdown.items.size()); ++i) {
    const float y = top + 6 + 32.0f * i;
    const bool on = i == dropdown.checked;
    const Rect row = {left + 6, y, left + width - 6, y + 30};
    if (on) canvas.Fill(row, 7, Tone::kAccent, 0.2f);
    canvas.Text(dropdown.items[i], {row.left + 10, y, row.right - 26, y + 30}, {12, on},
                Tone::kText);
    if (on) Glyph(Icon::kCheck, {row.right - 24, y, row.right - 4, y + 30}, 11, Tone::kAccentText);
    Add({dropdown.action, i, row, 7, dropdown.items[i] + (on ? ", selected" : ""), true,
         Role::kMenuItem});
  }
}

void Ui::DrawDialog(const Dialog& dialog, Size panel) {
  screen.controls.clear();
  screen.text.clear();
  canvas.Fill({0, 0, panel.width, panel.height}, 0, Tone::kShadow, 0.45f);
  // As tall as the body needs, so that a long job name never cuts the restore command.
  const float body = std::max(56.0f, canvas.TextHeight(dialog.body, 264, 12, false) + 4);
  const float height = 94 + body;
  const float left = panel.width / 2 - 150, top = (panel.height - height) / 2;
  canvas.Fill({left, top, left + 300, top + height}, 12, Tone::kSurface);
  canvas.Stroke({left, top, left + 300, top + height}, 12, Tone::kBorderStrong);
  Note(dialog.title, {left + 18, top + 12, left + 282, top + 40}, {15, true}, Tone::kText);
  Note(dialog.body, {left + 18, top + 44, left + 282, top + 44 + body},
       {12, false, Align::kLeft, true}, Tone::kMuted);
  const float row = top + height - 42;
  Button({left + 90, row, left + 182, row + 30}, "Cancel", std::nullopt, Action::kCancel);
  Button({left + 190, row, left + 282, row + 30}, dialog.ok, std::nullopt, Action::kConfirm,
         dialog.destructive ? ButtonKind::kDestructive : ButtonKind::kPrimary);
}

}  // namespace tinto::tray

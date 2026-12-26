// What was deleted: each entry with the days it has left and a button that brings it back.
#include <algorithm>

#include "panel.hpp"
#include "tabs.hpp"

namespace tinto::tray {

namespace {

constexpr float kRow = 52;  // a card and the space under it

const char* TargetName(app::DeleteTarget target) {
  switch (target) {
    case app::DeleteTarget::kTranscript: return "Transcripts";
    case app::DeleteTarget::kAudio: return "Audio";
    case app::DeleteTarget::kJob: break;
  }
  return "Whole job";
}

const char* TargetInSentence(app::DeleteTarget target) {
  switch (target) {
    case app::DeleteTarget::kTranscript: return "transcripts";
    case app::DeleteTarget::kAudio: return "audio";
    case app::DeleteTarget::kJob: break;
  }
  return "whole job";
}

void EntryCard(Ui& ui, const PanelModel& model, int index, float y) {
  const float x = kLeft, w = kContentWidth;
  const app::TrashEntry& entry = model.trash[static_cast<std::size_t>(index)];
  const std::string& label = entry.name.empty() ? entry.job_id : entry.name;
  const std::string left = std::to_string(entry.days_left) +
                           (entry.days_left == 1 ? " day left" : " days left");
  ui.Card({x, y, x + w, y + 44});
  ui.Note(label, {x + 12, y + 4, x + w - 114, y + 23}, {13, true}, Tone::kText);
  ui.Note(std::string(TargetName(entry.target)) + "  \u00B7  " + left,
          {x + 12, y + 22, x + w - 114, y + 40}, {11}, Tone::kMuted);
  // The button stays pressable while it restores, so the keyboard focus stays on the row; the
  // backend asks for an entry only once.
  const bool restoring = std::find(model.restoring.begin(), model.restoring.end(),
                                   entry.trash_id) != model.restoring.end();
  ui.Button({x + w - 108, y + 9, x + w - 8, y + 35}, restoring ? "Restoring\u2026" : "Restore",
            restoring ? std::nullopt : std::optional<Icon>(Icon::kUndo), Action::kRestore,
            ButtonKind::kPlain, true, index);
  ui.screen.controls.back().name =
      std::string(restoring ? "Restoring " : "Restore ") + label + ", " +
      TargetInSentence(entry.target);
}

}  // namespace

void DrawTrashTab(Ui& ui, const PanelModel& model, int scroll) {
  const float x = kLeft, w = kContentWidth, y = kContentTop;
  ui.Note("Kept for 15 days, then removed for good.", {x, y, x + w, y + 18}, {11}, Tone::kMuted);
  float top = y + 26;
  if (!model.trash_error.empty()) {
    ui.Note(model.trash_error, {x, top, x + w, top + 60}, {12, false, Align::kLeft, true},
            Tone::kError);
    return;
  }
  if (!model.trash_read || model.trash.empty()) {
    ui.Note(model.trash_read ? "Trash is empty" : "Reading the trash\u2026",
            {x, top, x + w, top + 30}, {13}, Tone::kMuted);
    return;
  }
  const int total = static_cast<int>(model.trash.size());
  // A second line holds what the last restore did and the page buttons, when there is either. The
  // notice alone already takes that line, so whether the list needs pages depends on it.
  const float line = y + 22;
  if (!model.notice.empty()) top = y + 48;
  const float room = std::min(ui.bottom, kPanelSize.height - 6) - top;
  const bool paged = total > static_cast<int>((room + 6) / kRow);
  if (!model.notice.empty() || paged) {
    ui.Note(model.notice, {x, line, x + (paged ? 124 : w), line + 18}, {11}, Tone::kAccentText);
    top = y + 48;
  }
  const auto [first, count] = ListPage(ui, total, scroll, line, top, kRow);
  for (int i = 0; i < count; ++i) EntryCard(ui, model, first + i, top + i * kRow);
}

}  // namespace tinto::tray

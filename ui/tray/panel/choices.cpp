// The job view's choices: the options of a stage run, the runs to align and what to delete.
#include <algorithm>

#include "panel.hpp"
#include "tabs.hpp"

namespace tinto::tray {

namespace {

// Index 0 of each list is automatic: nothing is sent and tinto decides.
const std::vector<std::string> kModels = {"Auto", "turbo", "medium", "small", "base"};
const std::vector<std::string> kLanguages = {"Auto", "es", "en", "pt", "fr", "de", "it", "ja"};
const std::vector<std::string> kThreads = {"Auto", "2", "4", "8", "12", "16"};
const std::vector<std::string> kSpeakers = {"Auto", "1", "2", "3", "4", "5", "6", "7", "8"};

constexpr std::size_t kMostRuns = 15;  // with "Latest", as many as the panel holds

int& Slot(StageOptions& options, Action menu, int arg) {
  switch (menu) {
    case Action::kModelMenu: return options.model;
    case Action::kLangMenu: return options.lang;
    case Action::kSpeakersMenu: return options.speakers;
    default: return options.threads[arg == static_cast<int>(app::Stage::kDiarize) ? 1 : 0];
  }
}

const std::vector<std::string>& Items(Action menu) {
  switch (menu) {
    case Action::kModelMenu: return kModels;
    case Action::kLangMenu: return kLanguages;
    case Action::kSpeakersMenu: return kSpeakers;
    default: return kThreads;
  }
}

Action MenuOf(int id) { return static_cast<Action>((id - 1) / 100000); }
int ArgOf(int id) { return (id - 1) % 100000; }

// The runs a list offers, newest first.
std::vector<app::RunInfo> Offered(const std::vector<app::RunInfo>& runs) {
  std::vector<app::RunInfo> out(runs.rbegin(), runs.rend());
  if (out.size() > kMostRuns) out.resize(kMostRuns);
  return out;
}

}  // namespace

std::string ChoiceText(const StageOptions& options, Action menu, int arg) {
  StageOptions copy = options;
  const auto& items = Items(menu);
  return items[static_cast<std::size_t>(Slot(copy, menu, arg))];
}

// "12-25 10:30:00" of a run ID "2026-12-25_10-30-00.412"; another ID as it is.
std::string RunLabel(const std::string& run_id) {
  if (run_id.size() < 19 || run_id[10] != '_') return run_id;
  return run_id.substr(5, 5) + " " + run_id.substr(11, 2) + ":" + run_id.substr(14, 2) + ":" +
         run_id.substr(17, 2);
}

StageAction StageActionFor(const JobItem& job, int stage) {
  const client::StageBar& bar = job.stages[static_cast<std::size_t>(stage)];
  if (bar.running) return StageAction::kStop;
  // Audio is written once: a recording is only started, into a job that has none.
  if (stage == 0) {
    return bar.complete || bar.failed || bar.paused ? StageAction::kNone : StageAction::kStart;
  }
  if (bar.paused || bar.failed) return StageAction::kResume;
  return bar.complete ? StageAction::kRunAgain : StageAction::kStart;
}

app::StageRequest MakeStageRequest(const std::string& job_id, app::Stage stage,
                                   const StageOptions& options) {
  app::StageRequest request;
  request.job_id = job_id;
  request.stage = stage;
  const auto number = [](const std::vector<std::string>& items, int index) {
    return std::stoi(items[static_cast<std::size_t>(index)]);
  };
  if (stage == app::Stage::kTranscribe) {
    if (options.model > 0) request.model = kModels[static_cast<std::size_t>(options.model)];
    if (options.lang > 0) request.lang = kLanguages[static_cast<std::size_t>(options.lang)];
    if (options.threads[0] > 0) request.threads = number(kThreads, options.threads[0]);
  } else if (stage == app::Stage::kDiarize) {
    if (options.threads[1] > 0) request.threads = number(kThreads, options.threads[1]);
    if (options.speakers > 0) request.speakers = number(kSpeakers, options.speakers);
  }
  return request;
}

Dropdown ChoiceDropdown(const PanelModel& model, int opener, Rect anchor) {
  const Action menu = MenuOf(opener);
  Dropdown list{true, anchor, std::max(anchor.right - anchor.left, 120.0f), {}, 0,
                Action::kChoose, opener};
  if (menu != Action::kTextRunMenu && menu != Action::kWhoRunMenu) {
    list.items = Items(menu);
    StageOptions copy = model.stage_options;
    list.checked = Slot(copy, menu, ArgOf(opener));
    return list;
  }
  const bool text = menu == Action::kTextRunMenu;
  const std::string& chosen = text ? model.align_text : model.align_who;
  list.width = 220;
  list.items = {"Latest"};
  list.values = {""};
  for (const auto& run : Offered(text ? model.runs.transcribe : model.runs.diarize)) {
    if (run.run_id == chosen) list.checked = static_cast<int>(list.items.size());
    std::string item = RunLabel(run.run_id);
    if (text && !run.model.empty()) item += " \xC2\xB7 " + run.model;
    if (!text && run.speakers > 0) item += " \xC2\xB7 " + std::to_string(run.speakers) + " speakers";
    list.items.push_back(item);
    list.values.push_back(run.run_id);
  }
  return list;
}

void Choose(PanelModel& model, const Dropdown& list, int item) {
  const Action menu = MenuOf(list.opener);
  if (menu != Action::kTextRunMenu && menu != Action::kWhoRunMenu) {
    Slot(model.stage_options, menu, ArgOf(list.opener)) = item;
    return;
  }
  std::string& chosen = menu == Action::kTextRunMenu ? model.align_text : model.align_who;
  chosen = list.values[static_cast<std::size_t>(item)];
}

Dropdown DeleteDropdown(Rect anchor) {
  // In the order of app::DeleteTarget, so that the index is the target.
  return {true, anchor, 180, {"Whole job", "Transcripts only", "Audio only"}, -1,
          Action::kAskDelete, Control{Action::kDelete}.id()};
}

Dialog DeleteDialog(const std::string& label, const std::string& job_id, app::DeleteTarget target) {
  const std::string name = "\xE2\x80\x9C" + label + "\xE2\x80\x9D";
  const std::string restore = " Restore within 15 days with: tinto restore " + job_id;
  Dialog dialog{true, "Delete job?", name + " goes to the trash." + restore, "Delete",
                Action::kDelete, true, target};
  if (target == app::DeleteTarget::kTranscript) {
    dialog.title = "Delete transcripts?";
    dialog.body = "Every transcript of " + name +
                  " goes to the trash. The audio and speaker labels stay." + restore +
                  " transcript";
  } else if (target == app::DeleteTarget::kAudio) {
    dialog.title = "Delete audio?";
    dialog.body = "The recording of " + name + " goes to the trash. Transcripts stay." + restore +
                  " audio";
  }
  return dialog;
}

}  // namespace tinto::tray

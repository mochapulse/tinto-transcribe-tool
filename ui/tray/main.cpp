// tinto-tray: the notification-area icon, its panel and right-click menu. It drives tinto through
// `tinto serve` (backend.cpp), lays out with panel/, draws with canvas_d2d.cpp and reads the
// recorder's live signal.
#include <windows.h>
#include <windowsx.h>

#include <shellapi.h>
#include <wrl/client.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shobjidl.h>
// initguid.h gives this file the definitions of the accessibility property IDs.
#include <initguid.h>
#include <oleacc.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "accessibility.hpp"
#include "backend.hpp"
#include "canvas_d2d.hpp"
#include "panel/panel.hpp"
#include "panel/widgets.hpp"
#include "render.hpp"
#include "resource.h"
#include "tinto/app/live_signal.hpp"
#include "update.hpp"

namespace fs = std::filesystem;

namespace tinto::tray {
namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kBackendMessage = WM_APP + 2;
constexpr UINT kInvokeMessage = WM_APP + 3;
constexpr UINT kEndRenameMessage = WM_APP + 4;  // wParam: RenameEnd, lParam: the edit control
constexpr UINT kFocusMessage = WM_APP + 5;      // wParam: the control to focus
constexpr UINT kTrayId = 1;
constexpr UINT_PTR kFrameTimer = 1;
constexpr UINT kFrameMs = 33;
// {8A6947C0-3E1C-480A-9835-431DEB32FB5F}. Only the installed tray uses it (UsesIconGuid): Windows ties it to the path
// that first registers it, so a test or development run must never do so.
constexpr GUID kTrayGuid = {0x8a6947c0, 0x3e1c, 0x480a, {0x98, 0x35, 0x43, 0x1d, 0xeb, 0x32, 0xfb, 0x5f}};

fs::path ExecutableDir() {
  std::wstring buffer(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  return fs::path(buffer.substr(0, length)).parent_path();
}

bool UsesIconGuid() {
  wchar_t* local = nullptr;
  std::size_t size = 0;
  if (_wdupenv_s(&local, &size, L"LOCALAPPDATA") != 0 || !local) return false;
  const fs::path app_data(local);
  free(local);
  return client::IsDefaultInstallDir(ExecutableDir(), app_data);
}

// The remembered theme lives with the other tinto data.
fs::path ThemeFile() { return client::DataDir() / "tray.ini"; }

Theme LoadTheme() {
  std::ifstream in(ThemeFile());
  std::string line;
  std::getline(in, line);
  if (line == "theme=light") return Theme::Light;
  if (line == "theme=dark") return Theme::Dark;
  return Theme::System;
}

void SaveTheme(Theme theme) {
  std::error_code ec;
  fs::create_directories(client::DataDir(), ec);
  std::ofstream out(ThemeFile(), std::ios::trunc);
  out << "theme="
      << (theme == Theme::Light ? "light" : theme == Theme::Dark ? "dark" : "system") << "\n";
}

// "Dec 24, 10:30" in local time, for a job without a name.
std::string LocalTime(const std::string& utc) {
  const auto seconds = client::ParseUtcSeconds(utc);
  if (!seconds) return utc;
  const std::time_t instant = static_cast<std::time_t>(*seconds);
  std::tm local{};
  if (localtime_s(&local, &instant) != 0) return utc;
  wchar_t text[64];
  if (wcsftime(text, 64, L"%b %d, %H:%M", &local) == 0) return utc;
  return Narrow(text);
}

// How the name edit ends.
enum RenameEnd : WPARAM { kCancelName, kSaveName, kSaveAndFocus, kSaveAndNext, kSaveAndPrevious };

// Enter, Esc, Tab and loss of focus of the native edit control. The window destroys it later,
// outside the control's own message.
LRESULT CALLBACK NameProc(HWND edit, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                          DWORD_PTR) {
  const auto end = [edit](RenameEnd how) {
    PostMessageW(GetParent(edit), kEndRenameMessage, how, reinterpret_cast<LPARAM>(edit));
  };
  switch (message) {
    case WM_KEYDOWN:
      if (wParam == VK_RETURN) end(kSaveAndFocus);
      if (wParam == VK_ESCAPE) end(kCancelName);
      if (wParam == VK_TAB) end(GetKeyState(VK_SHIFT) < 0 ? kSaveAndPrevious : kSaveAndNext);
      if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == VK_TAB) return 0;
      break;
    case WM_CHAR:
      if (wParam == L'\r' || wParam == L'\t' || wParam == 0x1B) return 0;  // no beep
      break;
    case WM_KILLFOCUS:
      end(kSaveName);
      break;
    case WM_NCDESTROY:
      RemoveWindowSubclass(edit, NameProc, id);
      break;
  }
  return DefSubclassProc(edit, message, wParam, lParam);
}

class Tray : public IAccessibleHost {
 public:
  explicit Tray(HINSTANCE instance) : instance_(instance) {}

  int Run() {
    if (!LoadMark() || !surface_.Init(mark_)) return 1;
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = &Tray::WindowProc;
    window_class.hInstance = instance_;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = mark_;
    window_class.lpszClassName = L"tinto-tray";
    window_class.style = CS_DBLCLKS;
    RegisterClassW(&window_class);
    taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
    // The panel is painted around the edit control, never over it.
    CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, window_class.lpszClassName, L"tinto",
                    WS_POPUP | WS_CLIPCHILDREN, 0, 0, 0, 0, nullptr, nullptr, instance_, this);
    if (!window_) return 1;
    // Explorer must be able to reach an elevated tray after a restart.
    ChangeWindowMessageFilterEx(window_, taskbar_created_, MSGFLT_ALLOW, nullptr);

    model_.theme = LoadTheme();
    model_.version = TINTO_VERSION;
    model_.high_contrast = HighContrast();
    model_.state = "Connecting\u2026";
    if (!LoadTrayIcon()) return 1;
    AddTrayIcon();  // without a taskbar yet, TaskbarCreated adds it later
    backend_ = std::make_unique<Backend>(ExecutableDir() / "tinto.exe", TINTO_VERSION,
                                         [window = window_] {
                                           PostMessageW(window, kBackendMessage, 0, 0);
                                         });

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    backend_.reset();
    if (edit_brush_) DeleteObject(edit_brush_);
    DestroyIcon(icon_);
    DestroyIcon(mark_);
    return 0;
  }

  bool LoadMark() {
    return SUCCEEDED(LoadIconMetric(instance_, MAKEINTRESOURCEW(IDI_TINTO), LIM_LARGE, &mark_));
  }

  // --- UI Automation ----------------------------------------------------------------

  std::wstring Title() override {
    return view_state_.menu ? L"tinto menu" : L"tinto Quick capture";
  }

  std::vector<AccessibleItem> Items() override {
    std::vector<AccessibleItem> items;
    if (!IsWindowVisible(window_)) return items;
    const Screen screen = Layout();
    AccessibleItem status;
    status.name = Widen(Description(screen));
    status.client = Pixels(view_state_.menu ? Rect{0, 0, kMenuSize.width, 52}
                                            : Rect{18, 98, 342, 156});
    items.push_back(status);
    for (const Control& control : screen.controls) {
      if (!control.focusable) continue;
      AccessibleItem item;
      item.id = control.id();
      item.name = Widen(control.name);
      item.client = Pixels(control.box);
      item.role = control.role;
      item.enabled = control.enabled;
      item.focused = keyboard_ && focus_ == control.id();
      items.push_back(item);
    }
    return items;
  }

  void Invoke(int id) override { PostMessageW(window_, kInvokeMessage, id, 0); }
  void Focus(int id) override { PostMessageW(window_, kFocusMessage, id, 0); }

 private:
  // What a screen reader hears before the controls.
  std::string Description(const Screen& screen) const {
    if (view_state_.menu || view_state_.dialog.open) return screen.text;
    std::string text = model_.state + ", " + model_.clock;
    static const char* const kStages[] = {"Record", "Transcribe", "Speakers"};
    for (int i = 0; i < 3 && model_.has_job; ++i) {
      text += std::string(", ") + kStages[i] + " " + StageText(model_.stages[i], i);
    }
    return screen.text.empty() ? text : text + ". " + screen.text;
  }

  Screen Layout() {
    Screen screen;
    surface_.Measure([&](ICanvas& canvas) {
      screen = DrawPanel(canvas, model_, view_state_, 0, 0);
    });
    return screen;
  }

  // Pixels per DIP: the monitor's scale, smaller when the screen cannot hold the panel.
  float Scale() const {
    const float scale = GetDpiForWindow(window_) / 96.0f;
    MONITORINFO info = {sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromPoint(anchor_, MONITOR_DEFAULTTONEAREST), &info)) return scale;
    return FitScale(scale, PanelSize(view_state_),
                    static_cast<float>(info.rcWork.right - info.rcWork.left),
                    static_cast<float>(info.rcWork.bottom - info.rcWork.top), 16);
  }

  RECT Pixels(const Rect& box) const {
    const float scale = Scale();
    return {std::lround(box.left * scale), std::lround(box.top * scale),
            std::lround(box.right * scale), std::lround(box.bottom * scale)};
  }

  // --- Tray icon ------------------------------------------------------------------------

  // The tray icon has no background, so it follows the taskbar theme, not the panel override.
  bool LoadTrayIcon() {
    HICON icon = nullptr;
    const int id = SystemUsesDark() ? IDI_TRAY_ON_DARK : IDI_TRAY_ON_LIGHT;
    if (FAILED(LoadIconMetric(instance_, MAKEINTRESOURCEW(id), LIM_SMALL, &icon))) return false;
    if (icon_) DestroyIcon(icon_);
    icon_ = icon;
    return true;
  }

  NOTIFYICONDATAW IconData() const {
    NOTIFYICONDATAW data = {sizeof(data)};
    data.hWnd = window_;
    data.uID = kTrayId;
    if (use_guid_) {
      data.uFlags = NIF_GUID;
      data.guidItem = kTrayGuid;
    }
    return data;
  }

  void FillIcon(NOTIFYICONDATAW& data) const {
    data.uFlags |= NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.hIcon = icon_;
    wcsncpy_s(data.szTip, tooltip_.c_str(), _TRUNCATE);
  }

  void AddTrayIcon() {
    // Windows ties a GUID to the path of the executable that first used it; any other copy,
    // or a refused GUID, uses the window and ID.
    for (const bool guid : {true, false}) {
      if (guid && !UsesIconGuid()) continue;
      use_guid_ = guid;
      NOTIFYICONDATAW data = IconData();
      FillIcon(data);
      data.uFlags |= NIF_MESSAGE;
      data.uCallbackMessage = kTrayMessage;
      if (guid) {
        NOTIFYICONDATAW stale = IconData();
        Shell_NotifyIconW(NIM_DELETE, &stale);  // left by a killed tray
      }
      if (Shell_NotifyIconW(NIM_ADD, &data)) {
        data.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &data);
        return;
      }
    }
  }

  void UpdateTrayIcon() {
    NOTIFYICONDATAW data = IconData();
    FillIcon(data);
    Shell_NotifyIconW(NIM_MODIFY, &data);
  }

  // A notification from the icon (NIF_INFO). Windows may hold it back (quiet time, disabled
  // notifications); the job result does not depend on it.
  void ShowAlert(const app::Alert& alert) {
    NOTIFYICONDATAW data = IconData();
    data.uFlags |= NIF_INFO;
    data.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON | NIIF_RESPECT_QUIET_TIME;
    data.hBalloonIcon = mark_;
    wcsncpy_s(data.szInfoTitle, Widen(alert.title).c_str(), _TRUNCATE);
    wcsncpy_s(data.szInfo, Widen(alert.body).c_str(), _TRUNCATE);
    if (!Shell_NotifyIconW(NIM_MODIFY, &data)) {
      std::error_code ec;
      fs::create_directories(client::DataDir() / "logs", ec);
      std::ofstream log(client::DataDir() / "logs" / "tinto.log", std::ios::app);
      log << "tray: notification not delivered: " << alert.title << "\n";
    }
  }

  // --- State ----------------------------------------------------------------------------

  void Update() {
    for (const auto& alert : backend_->TakeAlerts()) ShowAlert(alert);
    const Snapshot snapshot = backend_->Get();
    const client::JobView& view = snapshot.view;
    const bool was_recording = !recording_id_.empty();
    view_ = view;
    recording_id_ = view.recording_id;
    if (recording_id_ != signal_id_) ReleaseSignal();

    model_.phase = view.phase;
    model_.stages = view.stages;
    model_.recording = !view.recording_id.empty();
    model_.has_job = !view.job_id.empty();
    model_.job_recording = model_.recording && view.recording_id == view.job_id;
    model_.busy = view.busy;
    model_.job_id = view.job_id;
    model_.job_name = view.name.empty() ? view.job_id : view.name;
    model_.state = snapshot.ready            ? std::string(client::ToString(view.phase))
                   : snapshot.error.empty() ? std::string("Connecting\u2026")
                                            : std::string("tinto is not available");
    recorded_seconds_ = view.phase == client::Phase::kStarting ? 0.0 : snapshot.recorded_seconds;
    UpdateClock();

    model_.jobs.clear();
    for (const JobEntry& entry : snapshot.jobs) {
      model_.jobs.push_back(Listed(entry, snapshot.pending));
    }
    SelectViewed(snapshot);
    ReadTrash(snapshot);
    ReadTasks(snapshot);
    model_.devices = snapshot.devices;
    // A device that was unplugged falls back to the default one.
    std::string& device = model_.options.device;
    if (!model_.devices.empty() &&
        std::find(model_.devices.begin(), model_.devices.end(), device) == model_.devices.end()) {
      device.clear();
    }

    std::wstring tooltip = L"tinto - " + (snapshot.ready ? Widen(client::ToString(view.phase))
                                                         : std::wstring(L"not available"));
    for (int i = 1; i < 3; ++i) {
      if (view.stages[i].running && view.phase != client::Phase::kRecording) {
        tooltip += L" " + std::to_wstring(static_cast<int>(view.stages[i].fraction * 100)) + L"%";
      }
    }
    if (tooltip != tooltip_) {
      tooltip_ = tooltip;
      UpdateTrayIcon();
    }
    if (was_recording != !recording_id_.empty()) UpdateTimer();
    PositionEdit();
    OfferCuda();
    KeepShownFocus();
    Redraw();
  }

  // A poll can remove the focused control, such as the row of a restored entry: the keyboard
  // focus moves to one that is there. A control that is only disabled keeps it.
  void KeepShownFocus() {
    if (!keyboard_ || focus_ == 0 || edit_ || !IsWindowVisible(window_)) return;
    const Screen screen = Layout();
    for (const Control& control : screen.controls) {
      if (control.id() == focus_) return;
    }
    focus_ = KeepFocus(screen, focus_);
    AccessibleStructureChanged(window_, *this);
    if (focus_ != 0) AccessibleFocusChanged(window_, *this, focus_);
  }

  void ReadTasks(const Snapshot& snapshot) {
    model_.task = snapshot.task;
    model_.done_task = snapshot.done_task;
    model_.task_lines = snapshot.task_lines;
    model_.task_error = snapshot.task_error;
    model_.setup = snapshot.setup;
    model_.cuda = snapshot.cuda;
    model_.checking = snapshot.checking;
    model_.health = snapshot.health;
    model_.health_detailed = snapshot.health_detailed;
  }

  // The CUDA report that was asked for has arrived: with the user still on Setup, ask at once
  // whether to download. Otherwise the tab shows the report and the button asks.
  void OfferCuda() {
    if (!cuda_asked_ || model_.task != Task::kNone) return;
    cuda_asked_ = false;
    if (model_.cuda && CudaInstallable(*model_.cuda) && IsWindowVisible(window_) &&
        !view_state_.menu && view_state_.tab == Tab::kSetup && !view_state_.dialog.open &&
        !view_state_.dropdown.open) {
      view_state_.dialog = CudaDialog(model_.cuda->download_bytes);
      focus_ = Control{Action::kCancel}.id();
      Changed();
    }
  }

  // Opening Setup or Health reads the machine again.
  void CheckMachine() {
    if (!view_state_.menu &&
        (view_state_.tab == Tab::kSetup || view_state_.tab == Tab::kHealth)) {
      backend_->CheckHealth(false);
    }
  }

  // Runs a setup or calibration with the chosen options.
  void RunSetup(Task task) {
    const SetupOptions& options = model_.setup_options;
    app::SetupRequest request;
    request.lazy = options.lazy;
    request.verify = options.verify;
    request.skip_models = task == Task::kSetup && options.skip_models;
    request.clip = options.clip;
    backend_->Setup(task, std::move(request));
    ReadTasks(backend_->Get());
  }

  // The system file dialog; empty when cancelled. The panel stays while it is open.
  std::string PickClip() {
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog)))) {
      return {};
    }
    const COMDLG_FILTERSPEC filter[] = {{L"WAV audio", L"*.wav"}};
    dialog->SetFileTypes(1, filter);
    dialog->SetTitle(L"Calibration clip");
    FILEOPENDIALOGOPTIONS flags = 0;
    dialog->GetOptions(&flags);
    dialog->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    picking_ = true;
    const HRESULT shown = dialog->Show(window_);
    picking_ = false;
    SetForegroundWindow(window_);
    Microsoft::WRL::ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(shown) || FAILED(dialog->GetResult(&item)) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
      return {};
    }
    std::string chosen = Narrow(path);
    CoTaskMemFree(path);
    return chosen;
  }

  // Starts the window that updates tinto and opens the tray again; the tray closes after this.
  bool StartUpdate() {
    if (!UpdateBlocker(model_).empty()) return false;
    const fs::path folder = ExecutableDir();
    if (!StartUpdateWindow(folder / "tinto.exe", folder / "tinto-tray.exe", GetCurrentProcessId(),
                           true)) {
      update_error_ = "update: could not start PowerShell; run tinto update in a terminal";
      return false;
    }
    return true;
  }

  static JobItem Listed(const JobEntry& entry, const std::vector<StageCommand>& pending) {
    const client::JobView& view = entry.view;
    JobItem job;
    job.id = view.job_id;
    job.name = view.name;
    job.when = LocalTime(view.created);
    if (entry.seconds > 0) job.length = client::FormatClock(std::llround(entry.seconds));
    job.stages = view.stages;
    job.recording = !view.recording_id.empty() && view.recording_id == view.job_id;
    job.busy = view.busy;
    job.audio_deleted = entry.audio_deleted;
    job.problem = view.problem;
    for (const StageCommand& command : pending) {
      if (command.job_id == job.id) job.pending[static_cast<std::size_t>(command.stage)] = true;
    }
    return job;
  }

  // The job view shows the chosen job; when it is gone the list comes back. Its runs arrive
  // with a later poll.
  void SelectViewed(const Snapshot& snapshot) {
    model_.viewed = {};
    for (const JobItem& job : model_.jobs) {
      if (job.id == view_state_.job_id) model_.viewed = job;
    }
    if (model_.viewed.id.empty()) view_state_.job_view = false;

    if (runs_job_ != view_state_.job_id) {
      runs_job_ = view_state_.job_id;
      model_.align_text.clear();
      model_.align_who.clear();
      copy_notice_.clear();
    }
    const bool known = !runs_job_.empty() && snapshot.runs.job_id == runs_job_;
    model_.runs = known ? snapshot.runs : app::RunsResult{};
    transcript_ = known ? snapshot.transcript : fs::path();
    model_.has_transcript = !transcript_.empty();
    // A run that was deleted is no longer chosen.
    const auto keep = [](const std::vector<app::RunInfo>& runs, std::string& chosen) {
      if (std::none_of(runs.begin(), runs.end(),
                       [&](const app::RunInfo& run) { return run.run_id == chosen; })) {
        chosen.clear();
      }
    };
    if (known) {
      keep(model_.runs.transcribe, model_.align_text);
      keep(model_.runs.diarize, model_.align_who);
    }
    model_.notice = copy_notice_.empty() ? snapshot.notice : copy_notice_;
    // The job view reports its own job's failure, the other screens the shown job's.
    const std::string previous = model_.message;
    const bool viewing = view_state_.tab == Tab::kJobs && view_state_.job_view;
    model_.message = !update_error_.empty()     ? update_error_
                     : !snapshot.error.empty() ? snapshot.error
                     : viewing                 ? model_.viewed.problem
                                               : view_.problem;
    if (model_.message != previous) view_state_.banner_open = false;
  }

  void ReadTrash(const Snapshot& snapshot) {
    model_.trash_read = snapshot.trash_read;
    model_.trash = snapshot.trash.entries;
    model_.trash_error =
        snapshot.trash.outcome.ok() ? std::string() : snapshot.trash.outcome.message;
    model_.restoring = snapshot.restoring;
  }

  void ViewJob(const std::string& job_id) {
    view_state_.menu = false;
    view_state_.tab = Tab::kJobs;
    view_state_.job_view = true;
    view_state_.job_id = job_id;
    // The card or menu item that was pressed is gone: the focus goes to the way back.
    focus_ = Control{Action::kShowJobs}.id();
    Refresh();
    Place();
  }

  void Refresh() {
    const bool viewing = view_state_.tab == Tab::kJobs && view_state_.job_view;
    backend_->SetViewed(viewing ? view_state_.job_id : std::string());
    backend_->WatchTrash(view_state_.tab == Tab::kTrash);
    const Snapshot snapshot = backend_->Get();
    SelectViewed(snapshot);
    ReadTrash(snapshot);
    ReadTasks(snapshot);
  }

  void UpdateClock() {
    std::int64_t seconds = std::llround(recorded_seconds_);
    if (!recording_id_.empty()) {
      const auto started = client::ParseUtcSeconds(view_.created);
      seconds = started ? static_cast<std::int64_t>(std::time(nullptr)) - *started : 0;
    }
    model_.clock = client::FormatClock(seconds);
  }

  // The live signal is read only while recording and visible. A held reader would keep the
  // mapping of an ended recording alive.
  void ReleaseSignal() {
    reader_.reset();
    signal_id_.clear();
    model_.microphone.clear();
    model_.system.clear();
  }

  void ReadSignal() {
    if (!reader_) {
      reader_ = live::Reader::Open(recording_id_);
      signal_id_ = reader_ ? recording_id_ : std::string();
    }
    std::size_t got = 0;
    const auto read = [&](live::Source source, std::vector<client::Column>& columns) {
      columns.assign(kWaveColumns, {});
      if (!reader_) return;
      const auto snapshot = reader_->Read(source, samples_.data(), samples_.size());
      got += snapshot.count;
      client::WaveColumns(samples_.data(), snapshot.count, snapshot.end, kWaveBucket,
                          columns.data(), columns.size());
    };
    read(live::Source::kMicrophone, model_.microphone);
    read(live::Source::kSystem, model_.system);
    // Nothing from a dead or not yet writing recorder: let go and look again.
    if (got == 0) {
      reader_.reset();
      signal_id_.clear();
    }
  }

  void UpdateTimer() {
    if (IsWindowVisible(window_) && !recording_id_.empty()) {
      SetTimer(window_, kFrameTimer, kFrameMs, nullptr);
    } else {
      KillTimer(window_, kFrameTimer);
      ReleaseSignal();
    }
  }

  // --- Window ---------------------------------------------------------------------------

  bool Dark() const {
    return model_.theme == Theme::Dark || (model_.theme == Theme::System && SystemUsesDark());
  }

  void Redraw() { InvalidateRect(window_, nullptr, FALSE); }

  void ApplyFrame() {
    model_.high_contrast = HighContrast();
    const BOOL dark = Dark();
    DwmSetWindowAttribute(window_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(window_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    Redraw();
  }

  void Paint() {
    PAINTSTRUCT ps;
    BeginPaint(window_, &ps);
    const bool complete =
        surface_.Draw(window_, Scale() * 96.0f, Dark(), [this](ICanvas& canvas) {
          DrawPanel(canvas, model_, view_state_, hover_, keyboard_ ? focus_ : 0);
        });
    if (!complete) Redraw();
    EndPaint(window_, &ps);
  }

  // Sizes the panel next to the anchor point, inside the work area.
  void Place() {
    const float scale = Scale();
    const Size dips = PanelSize(view_state_);
    SIZE size = {std::lround(dips.width * scale), std::lround(dips.height * scale)};
    RECT place = {anchor_.x, anchor_.y, anchor_.x + size.cx, anchor_.y + size.cy};
    CalculatePopupWindowPosition(&anchor_, &size,
                                 TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_WORKAREA, nullptr, &place);
    SetWindowPos(window_, HWND_TOPMOST, place.left, place.top, size.cx, size.cy, SWP_SHOWWINDOW);
  }

  // Opens the panel on the capture tab, or the right-click menu.
  void Show(POINT anchor, bool keyboard, bool menu) {
    if (picking_) return;  // the file dialog is over the panel
    // A click on the icon deactivates the open panel first; do not reopen it at once.
    if (!keyboard && menu == view_state_.menu && GetTickCount64() - hidden_at_ < 250) return;
    EndRename(true);
    view_state_ = {};
    view_state_.menu = menu;
    anchor_ = anchor;
    keyboard_ = keyboard;
    focus_ = 0;
    hover_ = 0;
    // Move to the target monitor before reading its DPI.
    SetWindowPos(window_, nullptr, anchor.x, anchor.y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    UpdateClock();
    Place();
    SetForegroundWindow(window_);
    backend_->SetWatched(true);
    UpdateTimer();
    ApplyFrame();
    Changed();
  }

  // The controls changed: keep the focus on one of them and tell assistive technology.
  void Changed() {
    Refresh();
    focus_ = KeepFocus(Layout(), focus_);
    hover_ = 0;
    Redraw();
    AccessibleStructureChanged(window_, *this);
    if (keyboard_ && focus_ != 0) AccessibleFocusChanged(window_, *this, focus_);
  }

  void Hide() {
    if (!IsWindowVisible(window_)) return;
    EndRename(true);  // clicking away saves
    ShowWindow(window_, SW_HIDE);
    hidden_at_ = GetTickCount64();
    UpdateTimer();
    backend_->SetWatched(false);
    backend_->ClearError();
    copy_notice_.clear();
    update_error_.clear();
  }

  // Keyboard dismissal gives the focus back to the notification area.
  void Dismiss() {
    Hide();
    NOTIFYICONDATAW data = IconData();
    Shell_NotifyIconW(NIM_SETFOCUS, &data);
  }

  // --- Commands -------------------------------------------------------------------------

  void ToggleRecording() {
    if (!recording_id_.empty()) {
      backend_->StopRecording(recording_id_);
    } else {
      backend_->StartRecording(MakeRecordRequest(model_.options));
    }
  }

  void OpenFolder(const std::string& job_id) {
    if (job_id.empty()) return;
    const auto folder = client::JobDir(job_id);
    ShellExecuteW(window_, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }

  // --- Job view -------------------------------------------------------------------------

  // The viewed job's stage button: stop, start, run again or resume.
  void ActOnStage(app::Stage stage) {
    const JobItem& job = model_.viewed;
    if (job.id.empty()) return;
    const StageAction action = StageActionFor(job, static_cast<int>(stage));
    if (action == StageAction::kNone) return;
    if (action == StageAction::kStop) {
      backend_->StopStage(job.id, stage);
      return;
    }
    app::StageRequest request = MakeStageRequest(job.id, stage, model_.stage_options);
    if (stage == app::Stage::kRecord) {
      const app::RecordRequest record = MakeRecordRequest(model_.options);
      if (record.source != app::Source::kDefault) request.source = ToName(record.source);
      if (!record.device.empty()) request.device = record.device;
    }
    backend_->StartStage(std::move(request), action == StageAction::kResume);
  }

  static std::string ToName(app::Source source) {
    return source == app::Source::kInput    ? "input"
           : source == app::Source::kSystem ? "system"
                                            : "both";
  }

  void OpenTranscript() {
    if (transcript_.empty()) return;
    const auto opened = reinterpret_cast<INT_PTR>(ShellExecuteW(
        window_, L"open", transcript_.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    // No application for Markdown: Notepad always reads it.
    if (opened <= 32) {
      const std::wstring quoted = L"\"" + transcript_.wstring() + L"\"";
      ShellExecuteW(window_, L"open", L"notepad.exe", quoted.c_str(), nullptr, SW_SHOWNORMAL);
    }
  }

  bool CopyText(const std::wstring& text) {
    if (!OpenClipboard(window_)) return false;
    bool copied = false;
    const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (EmptyClipboard()) {
      if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void* target = GlobalLock(memory)) {
          std::memcpy(target, text.c_str(), bytes);
          GlobalUnlock(memory);
          copied = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
        }
        if (!copied) GlobalFree(memory);  // else the clipboard owns it
      }
    }
    CloseClipboard();
    return copied;
  }

  // Scrolls the job list by rows.
  void Scroll(int rows) {
    if (view_state_.menu || view_state_.dialog.open || view_state_.dropdown.open) return;
    const Screen screen = Layout();
    if (screen.list_total == 0) return;
    const int first = ScrolledTo(screen, rows);
    if (first == screen.list_first) return;
    view_state_.scroll = first;
    Changed();
  }

  // --- Name editing ---------------------------------------------------------------------

  // The job that Rename, Delete and Open folder act on: the viewed one, else the shown one.
  std::string TargetJob() const {
    return view_state_.tab == Tab::kJobs && view_state_.job_view ? view_state_.job_id
                                                                 : view_.job_id;
  }

  // The target's stored name; empty when it has none.
  std::string StoredName(const std::string& job_id) const {
    if (job_id == view_.job_id) return view_.name;
    for (const JobItem& job : model_.jobs) {
      if (job.id == job_id) return job.name;
    }
    return {};
  }

  // Puts a native edit control over the name, so keyboard layouts, the clipboard and screen
  // readers work. The job is fixed here, whatever a poll shows meanwhile.
  void BeginRename() {
    const std::string job = TargetJob();
    if (edit_ || job.empty() || view_state_.menu) return;
    const Rect field = Layout().name_field;
    if (field.right <= field.left) return;
    edit_job_ = job;
    edit_previous_ = StoredName(job);
    edit_ = CreateWindowExW(0, L"EDIT", Widen(edit_previous_).c_str(), WS_CHILD | ES_AUTOHSCROLL,
                            0, 0, 0, 0, window_, nullptr, instance_, nullptr);
    if (!edit_) return;
    SendMessageW(edit_, EM_SETLIMITTEXT, kMaxNameUnits, 0);
    SendMessageW(edit_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Job name"));
    SetWindowSubclass(edit_, NameProc, 1, 0);
    NameForScreenReaders(edit_, L"Job name");
    view_state_.renaming = true;
    PositionEdit();
    ShowWindow(edit_, SW_SHOW);
    SetFocus(edit_);
    SendMessageW(edit_, EM_SETSEL, 0, -1);
    Redraw();
  }

  static void NameForScreenReaders(HWND edit, const wchar_t* name) {
    Microsoft::WRL::ComPtr<IAccPropServices> services;
    if (SUCCEEDED(CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&services)))) {
      services->SetHwndPropStr(edit, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF,
                               PROPID_ACC_NAME, name);
    }
  }

  // Over the name, in the current layout and scale.
  void PositionEdit() {
    if (!edit_) return;
    const Rect field = Layout().name_field;
    if (field.right <= field.left) return;  // the job is no longer shown: stay in place
    const int height = -std::lround(12 * Scale());
    if (height != font_height_) {
      HFONT font = CreateFontW(height, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Segoe UI");
      SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
      if (edit_font_) DeleteObject(edit_font_);
      edit_font_ = font;
      font_height_ = height;
    }
    const RECT box = Pixels({field.left + 4, field.top + 2, field.right - 3, field.bottom - 3});
    SetWindowPos(edit_, nullptr, box.left, box.top, box.right - box.left, box.bottom - box.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
  }

  // Saves a new name or drops it. Recording goes on either way.
  void EndRename(bool save) {
    if (!edit_) return;
    const HWND edit = edit_;
    edit_ = nullptr;  // the focus change below reports back
    std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(edit)) + 1, L'\0');
    text.resize(static_cast<std::size_t>(
        GetWindowTextW(edit, text.data(), static_cast<int>(text.size()))));
    if (save && IsNewName(edit_previous_, Narrow(text))) {
      backend_->Rename(edit_job_, Narrow(text));
    }
    if (GetFocus() == edit) SetFocus(window_);
    DestroyWindow(edit);
    if (edit_font_) DeleteObject(edit_font_);
    edit_font_ = nullptr;
    font_height_ = 0;
    view_state_.renaming = false;
    Redraw();
  }

  void FinishRename(RenameEnd how, HWND edit) {
    if (!edit_ || edit != edit_) return;  // already ended
    EndRename(how != kCancelName);
    if (how == kSaveName) return;  // the focus is where the user put it
    keyboard_ = true;
    focus_ = Control{Action::kRename}.id();
    Changed();
    if (how == kSaveAndNext || how == kSaveAndPrevious) MoveFocus(how == kSaveAndPrevious);
  }

  // The edit control takes the panel's colors.
  LRESULT EditColors(HDC dc) {
    const COLORREF surface = ToneColor(Tone::kSurface, Dark());
    if (!edit_brush_ || surface != edit_color_) {
      if (edit_brush_) DeleteObject(edit_brush_);
      edit_brush_ = CreateSolidBrush(surface);
      edit_color_ = surface;
    }
    SetTextColor(dc, ToneColor(Tone::kText, Dark()));
    SetBkColor(dc, surface);
    return reinterpret_cast<LRESULT>(edit_brush_);
  }

  void AskDelete(app::DeleteTarget target) {
    view_state_.dropdown = {};
    if (model_.viewed.id.empty()) return;
    confirm_job_ = model_.viewed.id;
    view_state_.dialog = DeleteDialog(model_.viewed.Label(), target);
    focus_ = Control{Action::kCancel}.id();
  }

  // Exactly the listed entry, whatever else of the job is in the trash.
  void Restore(const app::TrashEntry& entry) {
    backend_->Restore({entry.job_id, entry.target, entry.trash_id},
                      entry.name.empty() ? entry.job_id : entry.name);
  }

  void SetTheme(Theme theme) {
    model_.theme = theme;
    SaveTheme(theme);
    ApplyFrame();
  }

  void Activate(int id) {
    EndRename(true);
    const Screen screen = Layout();
    const Control* found = nullptr;
    for (const Control& control : screen.controls) {
      if (control.id() == id) found = &control;
    }
    if (!found || !found->enabled) return;
    const Control control = *found;
    copy_notice_.clear();
    switch (control.action) {
      case Action::kDismiss:
      case Action::kCancel:
        focus_ = CloseOverlay(view_state_);
        break;
      case Action::kSelectTab:
        view_state_.menu = false;
        view_state_.tab = static_cast<Tab>(control.arg);
        view_state_.job_view = false;
        view_state_.scroll = 0;
        Place();
        CheckMachine();
        break;
      case Action::kShowJob:
        ViewJob(model_.jobs[static_cast<std::size_t>(control.arg)].id);
        break;
      case Action::kShowCurrentJob:
        ViewJob(view_.job_id);
        break;
      case Action::kRecordingOptions:
        view_state_.menu = false;
        view_state_.tab = Tab::kCapture;
        view_state_.job_view = false;
        focus_ = Control{Action::kSetSource, static_cast<int>(model_.options.source)}.id();
        Place();
        break;
      case Action::kSetSource:
        model_.options.source = static_cast<SourceChoice>(control.arg);
        break;
      case Action::kDeviceMenu:
        view_state_.dropdown = DeviceDropdown(model_.devices, model_.options.device, control.box);
        focus_ = Control{Action::kSetDevice, view_state_.dropdown.checked}.id();
        break;
      case Action::kSetDevice:
        model_.options.device =
            control.arg == 0
                ? std::string()
                : view_state_.dropdown.items[static_cast<std::size_t>(control.arg)];
        view_state_.dropdown = {};
        focus_ = Control{Action::kDeviceMenu}.id();
        break;
      case Action::kToggleProcess:
        model_.options.process = !model_.options.process;
        break;
      case Action::kShowJobs:
        view_state_.job_view = false;
        break;
      case Action::kThemeMenu:
        view_state_.dropdown = ThemeDropdown(model_.theme, control.box);
        focus_ = Control{Action::kSetTheme, static_cast<int>(model_.theme)}.id();
        break;
      case Action::kSetTheme:
        view_state_.dropdown = {};
        focus_ = Control{Action::kThemeMenu}.id();
        SetTheme(static_cast<Theme>(control.arg));
        break;
      case Action::kCycleTheme:
        SetTheme(static_cast<Theme>((static_cast<int>(model_.theme) + 1) % 3));
        break;
      case Action::kToggleRecording:
        ToggleRecording();
        if (view_state_.menu) {
          Dismiss();
          return;
        }
        break;
      case Action::kRename:
        BeginRename();
        if (edit_) return;  // the focus is in the edit control
        break;
      case Action::kName:
        break;  // only a double click edits
      case Action::kOpenFolder:
        OpenFolder(TargetJob());
        break;
      case Action::kDelete:
        view_state_.dropdown = DeleteDropdown(control.box);
        focus_ = Control{Action::kAskDelete}.id();
        break;
      case Action::kAskDelete:
        AskDelete(static_cast<app::DeleteTarget>(control.arg));
        break;
      case Action::kConfirm:
        if (view_state_.dialog.action == Action::kDelete) {
          const app::DeleteTarget target = view_state_.dialog.target;
          backend_->Delete(confirm_job_, target);
          if (target == app::DeleteTarget::kJob) {
            view_state_.job_view = false;
            focus_ = Control{Action::kSelectTab, static_cast<int>(Tab::kJobs)}.id();
          } else {
            focus_ = Control{Action::kDelete}.id();
          }
        }
        if (view_state_.dialog.action == Action::kCuda) {
          backend_->SetupCuda({true, view_state_.dialog.bytes});
          focus_ = Control{Action::kCuda}.id();
        }
        if (view_state_.dialog.action == Action::kUpdate) {
          focus_ = Control{Action::kUpdate}.id();
          if (StartUpdate()) {
            DestroyWindow(window_);
            return;
          }
        }
        view_state_.dialog = {};
        break;
      case Action::kToggleLazy:
        model_.setup_options.lazy = !model_.setup_options.lazy;
        // A model that is not downloaded cannot be measured.
        if (model_.setup_options.lazy) model_.setup_options.verify = false;
        break;
      case Action::kToggleVerify:
        model_.setup_options.verify = !model_.setup_options.verify;
        if (model_.setup_options.verify) model_.setup_options.lazy = false;
        break;
      case Action::kToggleSkipModels:
        model_.setup_options.skip_models = !model_.setup_options.skip_models;
        break;
      case Action::kToggleClip:
        model_.setup_options.clip =
            model_.setup_options.clip.empty() ? PickClip() : std::string();
        break;
      case Action::kCalibrate:
        RunSetup(Task::kCalibrate);
        break;
      case Action::kRunSetup:
        RunSetup(Task::kSetup);
        break;
      case Action::kCuda:
        if (model_.cuda && CudaInstallable(*model_.cuda)) {
          view_state_.dialog = CudaDialog(model_.cuda->download_bytes);
          focus_ = Control{Action::kCancel}.id();
        } else {
          cuda_asked_ = true;
          backend_->SetupCuda({});
        }
        break;
      case Action::kCheckHealth:
        backend_->CheckHealth(false);
        break;
      case Action::kDoctor:
        backend_->CheckHealth(true);
        break;
      case Action::kUpdate:
        view_state_.dialog = UpdateDialog();
        focus_ = Control{Action::kCancel}.id();
        break;
      case Action::kRestore:
        Restore(model_.trash[static_cast<std::size_t>(control.arg)]);
        break;
      case Action::kScrollUp:
      case Action::kScrollDown:
        view_state_.scroll = ScrolledTo(
            screen, control.action == Action::kScrollUp ? -screen.list_page : screen.list_page);
        break;
      case Action::kStageAct:
        ActOnStage(static_cast<app::Stage>(control.arg));
        break;
      case Action::kModelMenu:
      case Action::kLangMenu:
      case Action::kThreadsMenu:
      case Action::kSpeakersMenu:
      case Action::kTextRunMenu:
      case Action::kWhoRunMenu:
        view_state_.dropdown = ChoiceDropdown(model_, id, control.box);
        focus_ = Control{Action::kChoose, view_state_.dropdown.checked}.id();
        break;
      case Action::kChoose:
        Choose(model_, view_state_.dropdown, control.arg);
        focus_ = view_state_.dropdown.opener;
        view_state_.dropdown = {};
        break;
      case Action::kAlign:
        backend_->Align({model_.viewed.id, model_.align_text, model_.align_who});
        break;
      case Action::kOpenTranscript:
        OpenTranscript();
        break;
      case Action::kCopyId:
        copy_notice_ = CopyText(Widen(model_.viewed.id)) ? "ID copied" : "Could not copy the ID";
        break;
      case Action::kToggleBanner:
        view_state_.banner_open = !view_state_.banner_open;
        break;
      case Action::kQuit:
        DestroyWindow(window_);
        return;
    }
    if (IsWindowVisible(window_)) Changed();
  }

  int HitTest(LPARAM point) {
    const float scale = Scale();
    const float x = GET_X_LPARAM(point) / scale, y = GET_Y_LPARAM(point) / scale;
    const Screen screen = Layout();
    int hit = 0;
    for (const Control& control : screen.controls) {  // the last drawn is on top
      const Rect& box = control.box;
      if (x >= box.left && x <= box.right && y >= box.top && y <= box.bottom) hit = control.id();
    }
    return hit;
  }

  void MoveFocus(bool back) {
    const Screen screen = Layout();
    std::vector<int> ids;
    int at = -1;
    for (const Control& control : screen.controls) {
      if (!control.focusable || !control.enabled) continue;
      if (control.id() == focus_) at = static_cast<int>(ids.size());
      ids.push_back(control.id());
    }
    if (ids.empty()) return;
    const int count = static_cast<int>(ids.size());
    // The first key only shows where the focus is.
    if (keyboard_ || at < 0) {
      at = at < 0 ? 0 : (at + (back ? count - 1 : 1)) % count;
    }
    keyboard_ = true;
    focus_ = ids[at];
    Redraw();
    AccessibleFocusChanged(window_, *this, focus_);
  }

  // Assistive technology moves the focus, as Tab does.
  void SetKeyboardFocus(int id) {
    EndRename(true);
    keyboard_ = true;
    focus_ = id;
    Redraw();
    AccessibleFocusChanged(window_, *this, focus_);
  }

  // Arrow keys on the first or last shown job bring the next one into view.
  bool ScrollList(bool back) {
    if (!keyboard_ || view_state_.dialog.open || view_state_.dropdown.open) return false;
    if (!ScrollFocus(Layout(), back, view_state_, focus_)) return false;
    Changed();
    return true;
  }

  // Shift+F10 and the menu key show the menu where the panel is.
  void OpenMenu() {
    EndRename(true);
    view_state_.dialog = {};
    view_state_.dropdown = {};
    view_state_.menu = true;
    keyboard_ = true;
    focus_ = 0;
    Place();
    Changed();
  }

  void Key(WPARAM key) {
    const bool shift = GetKeyState(VK_SHIFT) < 0;
    if (key == VK_ESCAPE) {
      if (view_state_.dialog.open) {
        Activate(Control{Action::kCancel}.id());
      } else if (view_state_.dropdown.open) {
        Activate(Control{Action::kDismiss}.id());
      } else {
        Dismiss();
      }
    } else if ((key == VK_UP || key == VK_DOWN) && ScrollList(key == VK_UP)) {
      return;
    } else if (key == VK_PRIOR || key == VK_NEXT || key == VK_HOME || key == VK_END) {
      const Screen screen = Layout();
      Scroll(key == VK_HOME    ? -screen.list_total
             : key == VK_END   ? screen.list_total
             : key == VK_PRIOR ? -screen.list_page
                               : screen.list_page);
    } else if (key == VK_TAB || key == VK_LEFT || key == VK_RIGHT || key == VK_UP ||
               key == VK_DOWN) {
      MoveFocus(key == VK_LEFT || key == VK_UP || (key == VK_TAB && shift));
    } else if (keyboard_ && (key == VK_RETURN || key == VK_SPACE)) {
      Activate(focus_);
    } else if (key == VK_F2 && !view_state_.dialog.open && !view_state_.dropdown.open &&
               (view_state_.tab == Tab::kCapture ||
                (view_state_.tab == Tab::kJobs && view_state_.job_view))) {
      keyboard_ = true;
      BeginRename();
    } else if (key == VK_APPS && !view_state_.menu) {
      OpenMenu();
    }
  }

  LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam) {
    if (taskbar_created_ != 0 && message == taskbar_created_) {
      AddTrayIcon();
      return 0;
    }
    switch (message) {
      case kTrayMessage: {
        const UINT event = LOWORD(lParam);
        if (event == WM_CONTEXTMENU || event == NIN_SELECT || event == NIN_KEYSELECT) {
          Show({GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)}, event == NIN_KEYSELECT,
               event == WM_CONTEXTMENU);
        }
        return 0;
      }
      case kBackendMessage:
        if (backend_) Update();
        return 0;
      case kInvokeMessage:
        Activate(static_cast<int>(wParam));
        return 0;
      case kFocusMessage:
        SetKeyboardFocus(static_cast<int>(wParam));
        return 0;
      case kEndRenameMessage:
        FinishRename(static_cast<RenameEnd>(wParam), reinterpret_cast<HWND>(lParam));
        return 0;
      case WM_CTLCOLOREDIT:
        return EditColors(reinterpret_cast<HDC>(wParam));
      case WM_GETOBJECT:
        return AccessibleObject(window_, wParam, lParam, *this);
      case WM_PAINT:
        Paint();
        return 0;
      case WM_SIZE:
        surface_.Resize(LOWORD(lParam), HIWORD(lParam));
        return 0;
      case WM_DPICHANGED:
        if (IsWindowVisible(window_)) Place();  // the fitted scale, not the suggested rectangle
        PositionEdit();
        Redraw();
        return 0;
      case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && !picking_) Hide();
        return 0;
      case WM_SETTINGCHANGE:
      case WM_THEMECHANGED:
      case WM_SYSCOLORCHANGE:
        if (message != WM_SETTINGCHANGE ||
            (lParam && wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) ||
            wParam == SPI_SETHIGHCONTRAST) {
          if (LoadTrayIcon()) UpdateTrayIcon();
          ApplyFrame();
          if (edit_) InvalidateRect(edit_, nullptr, TRUE);
        }
        return 0;
      case WM_TIMER:
        ReadSignal();
        UpdateClock();
        Redraw();
        return 0;
      case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, window_, 0};
        TrackMouseEvent(&track);
        const int hover = HitTest(lParam);
        if (hover != hover_) {
          hover_ = hover;
          Redraw();
        }
        return 0;
      }
      case WM_MOUSELEAVE:
        hover_ = 0;
        Redraw();
        return 0;
      case WM_LBUTTONDOWN:
        swallow_up_ = false;
        EndRename(true);  // clicking away saves; the press still counts
        return 0;
      case WM_LBUTTONDBLCLK: {
        swallow_up_ = false;
        EndRename(true);
        const int hit = HitTest(lParam);
        if (hit == Control{Action::kName}.id()) {
          keyboard_ = false;
          BeginRename();
          swallow_up_ = edit_ != nullptr;  // the release of this click must not end it
        }
        return 0;
      }
      case WM_LBUTTONUP:
        if (swallow_up_) {
          swallow_up_ = false;
          return 0;
        }
        keyboard_ = false;
        Activate(HitTest(lParam));
        return 0;
      case WM_MOUSEWHEEL: {
        // Touchpads send parts of a notch.
        wheel_ += GET_WHEEL_DELTA_WPARAM(wParam);
        const int rows = wheel_ / WHEEL_DELTA;
        wheel_ -= rows * WHEEL_DELTA;
        if (rows != 0) {
          EndRename(true);
          Scroll(-rows);
        }
        return 0;
      }
      case WM_KEYDOWN:
        Key(wParam);
        return 0;
      case WM_SYSKEYDOWN:
        if (wParam == VK_F10 && GetKeyState(VK_SHIFT) < 0) {
          if (!view_state_.menu) OpenMenu();
          return 0;
        }
        break;
      case WM_CLOSE:
        // Alt+F4 closes the panel; only "Quit tinto tray" or the session ends the icon.
        if (IsWindowVisible(window_)) {
          Dismiss();
        } else {
          DestroyWindow(window_);
        }
        return 0;
      case WM_DESTROY: {
        KillTimer(window_, kFrameTimer);
        NOTIFYICONDATAW data = IconData();
        Shell_NotifyIconW(NIM_DELETE, &data);
        AccessibleDisconnect(window_);
        PostQuitMessage(0);
        return 0;
      }
      default:
        break;
    }
    return DefWindowProcW(window_, message, wParam, lParam);
  }

  static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
      auto* self = static_cast<Tray*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
      self->window_ = window;
      SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Tray*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    return self ? self->Handle(message, wParam, lParam)
                : DefWindowProcW(window, message, wParam, lParam);
  }

  HINSTANCE instance_;
  HWND window_ = nullptr;
  HICON icon_ = nullptr;  // tray
  HICON mark_ = nullptr;  // drawn in the panel
  UINT taskbar_created_ = 0;
  bool use_guid_ = false;
  std::wstring tooltip_ = L"tinto";
  Surface surface_;
  PanelModel model_;
  ViewState view_state_;
  std::string confirm_job_;  // the job the delete dialog is about
  std::string runs_job_;     // the job the chosen runs belong to
  std::string copy_notice_;
  fs::path transcript_;      // of the viewed job
  int wheel_ = 0;
  client::JobView view_;
  std::string recording_id_;
  double recorded_seconds_ = 0.0;
  std::unique_ptr<Backend> backend_;
  std::unique_ptr<live::Reader> reader_;
  std::string signal_id_;
  std::vector<float> samples_ = std::vector<float>((kWaveColumns + 1) * kWaveBucket);
  POINT anchor_ = {};
  ULONGLONG hidden_at_ = 0;
  int hover_ = 0;  // Control ids; 0 is none
  int focus_ = 0;
  bool keyboard_ = false;  // the focus ring shows only after keyboard use
  HWND edit_ = nullptr;    // the native name edit, over the panel while renaming
  std::string edit_job_;
  std::string edit_previous_;
  HFONT edit_font_ = nullptr;
  int font_height_ = 0;
  HBRUSH edit_brush_ = nullptr;
  COLORREF edit_color_ = 0;
  bool swallow_up_ = false;  // the release that follows the double click
  bool cuda_asked_ = false;  // the next CUDA report opens its confirmation
  bool picking_ = false;     // the file dialog is open
  std::string update_error_;  // why the update window did not start
};

}  // namespace
}  // namespace tinto::tray

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  using namespace tinto::tray;
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  const std::wstring option = argc > 1 ? argv[1] : L"";
  // --check-resources: the embedded icons load (packaging check).
  if (option == L"--check-resources") {
    for (const int id : {IDI_TINTO, IDI_TRAY_ON_DARK, IDI_TRAY_ON_LIGHT}) {
      HICON icon = nullptr;
      if (FAILED(LoadIconMetric(instance, MAKEINTRESOURCEW(id), LIM_SMALL, &icon))) return 1;
      DestroyIcon(icon);
    }
    return 0;
  }
  // --render <directory>: write the panel in light and dark to PNG files and exit.
  if (option == L"--render") {
    HICON mark = nullptr;
    Surface surface;
    if (argc < 3 || FAILED(LoadIconMetric(instance, MAKEINTRESOURCEW(IDI_TINTO), LIM_LARGE, &mark)) ||
        !surface.Init(mark)) {
      return 2;
    }
    return SUCCEEDED(RenderScreens(surface, argv[2])) ? 0 : 1;
  }
  LocalFree(argv);

  // One tray per logon session.
  CreateMutexW(nullptr, FALSE, tinto::client::kTrayMutex);
  if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

  const int result = Tray(instance).Run();
  CoUninitialize();
  return result;
}

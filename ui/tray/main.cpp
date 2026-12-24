// tinto-tray: the notification-area icon and the Quick capture panel. It drives tinto through
// `tinto serve` (backend.cpp), draws with panel.cpp and reads the recorder's live signal.
#include <windows.h>
#include <windowsx.h>

#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>

#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "accessibility.hpp"
#include "backend.hpp"
#include "dialog_ids.h"
#include "panel.hpp"
#include "resource.h"
#include "tinto/app/live_signal.hpp"

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace tinto::tray {
namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kBackendMessage = WM_APP + 2;
constexpr UINT kInvokeMessage = WM_APP + 3;
constexpr UINT kTrayId = 1;
constexpr UINT_PTR kFrameTimer = 1;
constexpr UINT kFrameMs = 33;
// {8A6947C0-3E1C-480A-9835-431DEB32FB5F}. Only the installed tray uses it (UsesIconGuid): Windows ties it to the path
// that first registers it, so a test or development run must never do so.
constexpr GUID kTrayGuid = {0x8a6947c0, 0x3e1c, 0x480a, {0x98, 0x35, 0x43, 0x1d, 0xeb, 0x32, 0xfb, 0x5f}};

enum MenuId : int { kMenuRecord = 1, kMenuRename, kMenuFolder, kMenuDelete, kMenuQuit };

std::wstring Widen(const std::string& text) {
  if (text.empty()) return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                       nullptr, 0);
  std::wstring out(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
  return out;
}

std::string Narrow(const std::wstring& text) {
  if (text.empty()) return {};
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                       nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                      nullptr, nullptr);
  return out;
}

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
std::wstring LocalTime(const std::string& utc) {
  const auto seconds = client::ParseUtcSeconds(utc);
  if (!seconds) return Widen(utc);
  const std::time_t instant = static_cast<std::time_t>(*seconds);
  std::tm local{};
  if (localtime_s(&local, &instant) != 0) return Widen(utc);
  wchar_t text[64];
  if (wcsftime(text, 64, L"%b %d, %H:%M", &local) == 0) return Widen(utc);
  return text;
}

struct Name {
  std::wstring value;
};

INT_PTR CALLBACK RenameProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
  if (message == WM_INITDIALOG) {
    SetWindowLongPtrW(dialog, DWLP_USER, lParam);
    const auto* name = reinterpret_cast<Name*>(lParam);
    SendDlgItemMessageW(dialog, IDC_NAME, EM_SETLIMITTEXT, 240, 0);
    SetDlgItemTextW(dialog, IDC_NAME, name->value.c_str());
    SendDlgItemMessageW(dialog, IDC_NAME, EM_SETSEL, 0, -1);
    return TRUE;
  }
  if (message != WM_COMMAND) return FALSE;
  if (LOWORD(wParam) == IDOK) {
    wchar_t text[256] = {};
    GetDlgItemTextW(dialog, IDC_NAME, text, 256);
    reinterpret_cast<Name*>(GetWindowLongPtrW(dialog, DWLP_USER))->value = text;
    EndDialog(dialog, IDOK);
    return TRUE;
  }
  if (LOWORD(wParam) == IDCANCEL) {
    EndDialog(dialog, IDCANCEL);
    return TRUE;
  }
  return FALSE;
}

class Tray : public IAccessibleHost {
 public:
  explicit Tray(HINSTANCE instance) : instance_(instance) {}

  int Run() {
    if (!LoadMark() || !painter_.Init(mark_)) return 1;
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = &Tray::WindowProc;
    window_class.hInstance = instance_;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = mark_;
    window_class.lpszClassName = L"tinto-tray";
    RegisterClassW(&window_class);
    taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
    CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, window_class.lpszClassName, L"tinto",
                    WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance_, this);
    if (!window_) return 1;
    // Explorer must be able to reach an elevated tray after a restart.
    ChangeWindowMessageFilterEx(window_, taskbar_created_, MSGFLT_ALLOW, nullptr);

    model_.theme = LoadTheme();
    model_.subtitle = L"Connecting\u2026";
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
    DestroyIcon(icon_);
    DestroyIcon(mark_);
    return 0;
  }

  bool LoadMark() {
    return SUCCEEDED(LoadIconMetric(instance_, MAKEINTRESOURCEW(IDI_TINTO), LIM_LARGE, &mark_));
  }

  // --- UI Automation ----------------------------------------------------------------

  std::vector<AccessibleItem> Items() override {
    std::vector<AccessibleItem> items;
    if (!IsWindowVisible(window_)) return items;
    AccessibleItem status;
    status.name = model_.subtitle + L", " + model_.clock;
    static const wchar_t* const stages[] = {L"Record", L"Transcribe", L"Speakers"};
    for (int i = 0; i < 3; ++i) {
      const auto& stage = model_.stages[i];
      status.name += std::wstring(L", ") + stages[i] + L" " +
                     (stage.failed     ? std::wstring(L"failed")
                      : stage.paused   ? std::wstring(L"paused")
                      : stage.complete ? std::wstring(L"complete")
                      : stage.running  ? std::wstring(L"running ") +
                                             std::to_wstring(static_cast<int>(stage.fraction * 100)) +
                                             L"%"
                                       : std::wstring(L"pending"));
    }
    if (!model_.message.empty()) status.name += L". " + model_.message;
    status.client = Pixels({90, 56, 260, 114});
    items.push_back(status);
    const auto hits = PanelHits(model_);
    for (int i = 0; i < static_cast<int>(hits.size()); ++i) {
      AccessibleItem item;
      item.id = i + 1;
      item.name = hits[i].name;
      item.client = Pixels(hits[i].box);
      item.button = true;
      item.enabled = hits[i].enabled;
      item.focused = keyboard_ && focus_ == i;
      items.push_back(item);
    }
    return items;
  }

  void Invoke(int id) override { PostMessageW(window_, kInvokeMessage, id - 1, 0); }

 private:
  RECT Pixels(const D2D1_RECT_F& box) const {
    const float scale = GetDpiForWindow(window_) / 96.0f;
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

    const bool message_was_shown = !model_.message.empty();
    model_.phase = view.phase;
    model_.stages = view.stages;
    model_.has_job = !view.job_id.empty();
    model_.message = Widen(snapshot.error.empty() ? view.problem : snapshot.error);
    std::wstring subtitle = PhaseName(view.phase);
    if (!view.job_id.empty()) {
      subtitle += L"  \u00B7  " + (view.name.empty() ? LocalTime(view.created) : Widen(view.name));
    }
    model_.subtitle = snapshot.ready ? subtitle
                      : snapshot.error.empty() ? L"Connecting\u2026"
                                               : L"tinto is not available";
    recorded_seconds_ = view.phase == client::Phase::kStarting ? 0.0 : snapshot.recorded_seconds;
    UpdateClock();

    std::wstring tooltip = L"tinto - " + (snapshot.ready ? PhaseName(view.phase)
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
    if (message_was_shown != !model_.message.empty() && IsWindowVisible(window_)) Place();
    if (was_recording != !recording_id_.empty()) UpdateTimer();
    Redraw();
  }

  void UpdateClock() {
    std::int64_t seconds = std::llround(recorded_seconds_);
    if (!recording_id_.empty()) {
      const auto started = client::ParseUtcSeconds(view_.created);
      seconds = started ? static_cast<std::int64_t>(std::time(nullptr)) - *started : 0;
    }
    model_.clock = Widen(client::FormatClock(seconds));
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
    const BOOL dark = Dark();
    DwmSetWindowAttribute(window_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(window_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    Redraw();
  }

  void Paint() {
    PAINTSTRUCT ps;
    BeginPaint(window_, &ps);
    const float dpi = static_cast<float>(GetDpiForWindow(window_));
    if (!target_) {
      RECT rc;
      GetClientRect(window_, &rc);
      painter_.d2d()->CreateHwndRenderTarget(
          D2D1::RenderTargetProperties(),
          D2D1::HwndRenderTargetProperties(window_, D2D1::SizeU(rc.right, rc.bottom)), &target_);
    }
    if (target_) {
      target_->SetDpi(dpi, dpi);
      target_->BeginDraw();
      painter_.Draw(target_.Get(), model_, Dark(), hover_, keyboard_ ? focus_ : -1);
      if (target_->EndDraw() == D2DERR_RECREATE_TARGET) {
        target_.Reset();
        Redraw();
      }
    }
    EndPaint(window_, &ps);
  }

  // Sizes the panel next to the anchor point, inside the work area.
  void Place() {
    const UINT dpi = GetDpiForWindow(window_);
    const D2D1_SIZE_F dips = PanelSize(model_);
    SIZE size = {MulDiv(static_cast<int>(dips.width), dpi, 96),
                 MulDiv(static_cast<int>(dips.height), dpi, 96)};
    RECT place = {anchor_.x, anchor_.y, anchor_.x + size.cx, anchor_.y + size.cy};
    CalculatePopupWindowPosition(&anchor_, &size,
                                 TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_WORKAREA, nullptr, &place);
    SetWindowPos(window_, HWND_TOPMOST, place.left, place.top, size.cx, size.cy, SWP_SHOWWINDOW);
  }

  void Show(POINT anchor, bool keyboard) {
    // A click on the icon deactivates the open panel first; do not reopen it at once.
    if (!keyboard && GetTickCount64() - hidden_at_ < 250) return;
    anchor_ = anchor;
    keyboard_ = keyboard;
    focus_ = 0;
    hover_ = -1;
    // Move to the target monitor before reading its DPI.
    SetWindowPos(window_, nullptr, anchor.x, anchor.y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Place();
    SetForegroundWindow(window_);
    backend_->SetWatched(true);
    UpdateClock();
    UpdateTimer();
    ApplyFrame();
    if (keyboard_) AccessibleFocusChanged(window_, *this, focus_ + 1);
  }

  void Hide() {
    if (!IsWindowVisible(window_)) return;
    ShowWindow(window_, SW_HIDE);
    hidden_at_ = GetTickCount64();
    UpdateTimer();
    backend_->SetWatched(false);
    backend_->ClearError();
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
      backend_->StartRecording();
    }
  }

  void OpenFolder(const std::string& job_id) {
    if (job_id.empty()) return;
    const auto folder = client::JobDir(job_id);
    ShellExecuteW(window_, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }

  void Menu(POINT point) {
    // The job the menu was opened for, whatever a poll shows meanwhile.
    const client::JobView view = view_;
    const bool has_job = !view.job_id.empty();
    const bool starting = view.phase == client::Phase::kStarting;
    const bool stopping = view.phase == client::Phase::kStopping;
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | (starting || stopping ? MF_GRAYED : 0), kMenuRecord,
                view.recording_id.empty() ? L"&Start recording" : L"&Stop recording");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (has_job ? 0 : MF_GRAYED), kMenuRename, L"&Rename job\u2026");
    AppendMenuW(menu, MF_STRING | (has_job ? 0 : MF_GRAYED), kMenuFolder, L"&Open job folder");
    AppendMenuW(menu, MF_STRING | (has_job && !view.busy ? 0 : MF_GRAYED), kMenuDelete,
                L"&Delete job\u2026");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuQuit, L"&Quit tinto tray");
    modal_ = true;
    const int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_BOTTOMALIGN,
                                      point.x, point.y, 0, window_, nullptr);
    PostMessageW(window_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    switch (chosen) {
      case kMenuRecord:
        if (view.recording_id.empty()) {
          backend_->StartRecording();
        } else {
          backend_->StopRecording(view.recording_id);
        }
        break;
      case kMenuRename: {
        Name name{Widen(view.name)};
        if (DialogBoxParamW(instance_, MAKEINTRESOURCEW(IDD_RENAME), window_, RenameProc,
                            reinterpret_cast<LPARAM>(&name)) == IDOK) {
          backend_->Rename(view.job_id, Narrow(name.value));
        }
        break;
      }
      case kMenuFolder:
        OpenFolder(view.job_id);
        break;
      case kMenuDelete: {
        const std::wstring text =
            L"Move \u201C" + (view.name.empty() ? LocalTime(view.created) : Widen(view.name)) +
            L"\u201D to the trash?\n\nIts audio and transcripts can be restored for 15 days with:\n"
            L"tinto restore " + Widen(view.job_id);
        if (MessageBoxW(window_, text.c_str(), L"Delete job",
                        MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) == IDOK) {
          backend_->Delete(view.job_id);
        }
        break;
      }
      case kMenuQuit:
        DestroyWindow(window_);
        return;
      default:
        break;
    }
    modal_ = false;
    // A dialog may have left another window active.
    if (GetForegroundWindow() != window_) Hide();
  }

  void Activate(int index) {
    const auto hits = PanelHits(model_);
    if (index < 0 || index >= static_cast<int>(hits.size()) || !hits[index].enabled) return;
    switch (hits[index].button) {
      case Button::Theme:
        model_.theme = static_cast<Theme>((static_cast<int>(model_.theme) + 1) % 3);
        SaveTheme(model_.theme);
        ApplyFrame();
        break;
      case Button::Capture:
        ToggleRecording();
        break;
      case Button::Folder:
        OpenFolder(view_.job_id);
        break;
      case Button::More: {
        const RECT box = Pixels(hits[index].box);
        POINT point = {box.right, box.top};
        ClientToScreen(window_, &point);
        Menu(point);
        return;
      }
    }
    Redraw();
  }

  int HitTest(LPARAM point) const {
    const float scale = GetDpiForWindow(window_) / 96.0f;
    const float x = GET_X_LPARAM(point) / scale, y = GET_Y_LPARAM(point) / scale;
    const auto hits = PanelHits(model_);
    for (int i = 0; i < static_cast<int>(hits.size()); ++i) {
      const D2D1_RECT_F& box = hits[i].box;
      if (x >= box.left && x <= box.right && y >= box.top && y <= box.bottom) return i;
    }
    return -1;
  }

  void Key(WPARAM key) {
    const auto hits = PanelHits(model_);
    const int count = static_cast<int>(hits.size());
    const bool shift = GetKeyState(VK_SHIFT) < 0;
    if (key == VK_ESCAPE) {
      Dismiss();
    } else if (key == VK_TAB || key == VK_LEFT || key == VK_RIGHT || key == VK_UP ||
               key == VK_DOWN) {
      const bool back = key == VK_LEFT || key == VK_UP || (key == VK_TAB && shift);
      if (keyboard_) {
        // Skip disabled buttons.
        for (int step = 0; step < count; ++step) {
          focus_ = (focus_ + (back ? count - 1 : 1)) % count;
          if (hits[focus_].enabled) break;
        }
      }
      keyboard_ = true;
      Redraw();
      AccessibleFocusChanged(window_, *this, focus_ + 1);
    } else if (keyboard_ && (key == VK_RETURN || key == VK_SPACE)) {
      Activate(focus_);
    } else if (key == VK_APPS) {
      Activate(1);  // the "more" button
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
        if ((event == WM_CONTEXTMENU || event == NIN_SELECT || event == NIN_KEYSELECT) && !modal_) {
          Show({GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)}, event == NIN_KEYSELECT);
        }
        return 0;
      }
      case kBackendMessage:
        if (backend_) Update();
        return 0;
      case kInvokeMessage:
        if (!modal_) Activate(static_cast<int>(wParam));
        return 0;
      case WM_GETOBJECT:
        return AccessibleObject(window_, wParam, lParam, *this);
      case WM_PAINT:
        Paint();
        return 0;
      case WM_SIZE:
        if (target_) target_->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
        return 0;
      case WM_DPICHANGED: {
        const RECT* box = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(window_, nullptr, box->left, box->top, box->right - box->left,
                     box->bottom - box->top, SWP_NOZORDER | SWP_NOACTIVATE);
        Redraw();
        return 0;
      }
      case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && !modal_) Hide();
        return 0;
      case WM_SETTINGCHANGE:
      case WM_THEMECHANGED:
      case WM_SYSCOLORCHANGE:
        if (message != WM_SETTINGCHANGE ||
            (lParam && wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) ||
            wParam == SPI_SETHIGHCONTRAST) {
          if (LoadTrayIcon()) UpdateTrayIcon();
          ApplyFrame();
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
        hover_ = -1;
        Redraw();
        return 0;
      case WM_LBUTTONUP:
        keyboard_ = false;
        Activate(HitTest(lParam));
        return 0;
      case WM_KEYDOWN:
        Key(wParam);
        return 0;
      case WM_SYSKEYDOWN:
        if (wParam == VK_F10 && GetKeyState(VK_SHIFT) < 0) {
          Activate(1);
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
  Painter painter_;
  PanelModel model_;
  client::JobView view_;
  std::string recording_id_;
  double recorded_seconds_ = 0.0;
  std::unique_ptr<Backend> backend_;
  std::unique_ptr<live::Reader> reader_;
  std::string signal_id_;
  std::vector<float> samples_ = std::vector<float>((kWaveColumns + 1) * kWaveBucket);
  ComPtr<ID2D1HwndRenderTarget> target_;
  POINT anchor_ = {};
  ULONGLONG hidden_at_ = 0;
  int hover_ = -1;
  int focus_ = 0;
  bool keyboard_ = false;  // the focus ring shows only after keyboard use
  bool modal_ = false;     // a menu or dialog is open over the panel
};

// Fixed states for `--render`, so the layout can be reviewed without a recording.
std::vector<PanelModel> Samples() {
  const auto wave = [](float gain, float step) {
    std::vector<client::Column> columns(kWaveColumns);
    for (std::size_t i = 0; i < columns.size(); ++i) {
      const float level = gain * std::fabs(std::sin(i * step) * std::cos(i * 0.073f));
      columns[i] = {-level, level};
    }
    return columns;
  };
  PanelModel recording;
  recording.phase = client::Phase::kRecording;
  recording.clock = L"00:18:42";
  recording.subtitle = L"Recording  \u00B7  Design review";
  recording.has_job = true;
  recording.stages[0] = {0.0, true, false, false, false};
  recording.stages[1] = {0.35, true, false, false, false};
  recording.microphone = wave(0.6f, 0.19f);
  recording.system = wave(0.25f, 0.41f);

  PanelModel processing = recording;
  processing.phase = client::Phase::kDiarizing;
  processing.clock = L"00:14:07";
  processing.subtitle = L"Diarizing  \u00B7  A very long meeting name that has to be cut off";
  processing.stages = {{{1.0, false, false, false, true},
                        {1.0, false, false, false, true},
                        {0.62, true, false, false, false}}};
  processing.microphone.clear();
  processing.system.clear();

  PanelModel failed = processing;
  failed.theme = Theme::Dark;
  failed.phase = client::Phase::kFailed;
  failed.subtitle = L"Failed  \u00B7  Dec 24, 10:30";
  failed.stages[1] = {0.4, false, true, false, false};
  failed.stages[2] = {};
  failed.message = L"transcribe: the model file is missing; run tinto init to download it";

  PanelModel empty;
  empty.subtitle = L"No recordings yet";
  return {recording, processing, failed, empty};
}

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
    Painter painter;
    if (argc < 3 || FAILED(LoadIconMetric(instance, MAKEINTRESOURCEW(IDI_TINTO), LIM_LARGE, &mark)) ||
        !painter.Init(mark)) {
      return 2;
    }
    const std::wstring directory = argv[2];
    HRESULT hr = painter.RenderSheet(directory + L"\\panel-light.png", Samples(), false);
    if (SUCCEEDED(hr)) hr = painter.RenderSheet(directory + L"\\panel-dark.png", Samples(), true);
    return SUCCEEDED(hr) ? 0 : 1;
  }
  LocalFree(argv);

  // One tray per logon session.
  CreateMutexW(nullptr, FALSE, tinto::client::kTrayMutex);
  if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

  const int result = Tray(instance).Run();
  CoUninitialize();
  return result;
}

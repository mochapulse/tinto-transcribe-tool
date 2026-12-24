// Minimal Win32 + Direct2D + DirectWrite prototype: a tray icon that opens a small flyout.
// It checks that the stack builds and behaves on a real Windows desktop. No tinto logic here.
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <string>

#include "palette.hpp"
#include "resource.h"

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' \
version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using Microsoft::WRL::ComPtr;
namespace brand = tinto::branding;

namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kTrayId = 1;
constexpr float kWidth = 320.0f;   // DIPs
constexpr float kHeight = 190.0f;  // DIPs
const D2D1_RECT_F kThemeButton = {20.0f, 134.0f, 196.0f, 170.0f};
const D2D1_RECT_F kQuitButton = {208.0f, 134.0f, 300.0f, 170.0f};

enum class Theme { System, Light, Dark };

struct App {
    HWND window = nullptr;
    HICON icon = nullptr;
    UINT taskbarCreated = 0;
    ULONGLONG hiddenAt = 0;
    Theme theme = Theme::System;
    int hover = -1;
    int focus = 0;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> title, body, button;
    ComPtr<ID2D1HwndRenderTarget> target;
} app;

bool SystemUsesDark() {
    DWORD light = 1, size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

bool IsDark() {
    return app.theme == Theme::Dark || (app.theme == Theme::System && SystemUsesDark());
}

void ApplyFrame() {
    const BOOL dark = IsDark();
    DwmSetWindowAttribute(app.window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(app.window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    InvalidateRect(app.window, nullptr, FALSE);
}

D2D1_COLOR_F Color(COLORREF c) {
    return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f);
}

void Text(const std::wstring& text, IDWriteTextFormat* format, const D2D1_RECT_F& box,
          ID2D1SolidColorBrush* brush, COLORREF color) {
    brush->SetColor(Color(color));
    app.target->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, box, brush);
}

void Paint() {
    PAINTSTRUCT ps;
    BeginPaint(app.window, &ps);
    const float dpi = static_cast<float>(GetDpiForWindow(app.window));
    if (!app.target) {
        RECT rc;
        GetClientRect(app.window, &rc);
        app.d2d->CreateHwndRenderTarget(
            D2D1::RenderTargetProperties(),
            D2D1::HwndRenderTargetProperties(app.window, D2D1::SizeU(rc.right, rc.bottom)),
            &app.target);
    }
    ComPtr<ID2D1SolidColorBrush> brush;
    if (app.target &&
        SUCCEEDED(app.target->CreateSolidColorBrush(D2D1::ColorF(0), &brush))) {
        const bool dark = IsDark();
        const COLORREF surface = dark ? brand::dark_bg_surface : brand::light_bg_surface;
        const COLORREF subtle = dark ? brand::dark_bg_surface_subtle : brand::light_bg_surface_subtle;
        const COLORREF primary = dark ? brand::dark_text_primary : brand::light_text_primary;
        const COLORREF muted = dark ? brand::dark_text_muted : brand::light_text_muted;
        const COLORREF accent = dark ? brand::dark_accent : brand::light_accent;
        const COLORREF onAccent = dark ? brand::dark_text_on_accent : brand::light_text_on_accent;
        const COLORREF ring = dark ? brand::dark_focus_ring : brand::light_focus_ring;

        app.target->SetDpi(dpi, dpi);
        app.target->BeginDraw();
        app.target->Clear(Color(surface));

        Text(L"tinto", app.title.Get(), {20, 16, 300, 48}, brush.Get(), primary);
        Text(L"Quick capture \u00B7 prototype", app.body.Get(), {20, 56, 300, 76}, brush.Get(), muted);
        const wchar_t* mode = app.theme == Theme::System  ? L"System"
                              : app.theme == Theme::Light ? L"Light"
                                                          : L"Dark";
        const std::wstring info = L"Scale " + std::to_wstring(static_cast<int>(dpi / 96 * 100 + 0.5f)) +
                                  L"% \u00B7 " + (dark ? L"dark" : L"light");
        Text(info, app.body.Get(), {20, 82, 300, 102}, brush.Get(), muted);

        const D2D1_RECT_F boxes[] = {kThemeButton, kQuitButton};
        const std::wstring labels[] = {std::wstring(L"Theme: ") + mode, L"Quit"};
        for (int i = 0; i < 2; ++i) {
            const D2D1_ROUNDED_RECT shape = {boxes[i], 8, 8};
            brush->SetColor(Color(i == 0 ? accent : subtle));
            app.target->FillRoundedRectangle(shape, brush.Get());
            if (app.focus == i || app.hover == i) {
                brush->SetColor(Color(app.focus == i ? ring : muted));
                const D2D1_ROUNDED_RECT outline = {
                    {boxes[i].left - 3, boxes[i].top - 3, boxes[i].right + 3, boxes[i].bottom + 3}, 10, 10};
                app.target->DrawRoundedRectangle(outline, brush.Get(), app.focus == i ? 2.0f : 1.0f);
            }
            Text(labels[i], app.button.Get(), boxes[i], brush.Get(), i == 0 ? onAccent : primary);
        }
        if (app.target->EndDraw() == D2DERR_RECREATE_TARGET) {
            app.target.Reset();
            InvalidateRect(app.window, nullptr, FALSE);
        }
    }
    EndPaint(app.window, &ps);
}

int HitTest(LPARAM point) {
    const float scale = GetDpiForWindow(app.window) / 96.0f;
    const float x = GET_X_LPARAM(point) / scale, y = GET_Y_LPARAM(point) / scale;
    const D2D1_RECT_F boxes[] = {kThemeButton, kQuitButton};
    for (int i = 0; i < 2; ++i) {
        if (x >= boxes[i].left && x <= boxes[i].right && y >= boxes[i].top && y <= boxes[i].bottom) {
            return i;
        }
    }
    return -1;
}

void Activate(int control) {
    if (control == 0) {
        app.theme = static_cast<Theme>((static_cast<int>(app.theme) + 1) % 3);
        ApplyFrame();
    } else if (control == 1) {
        DestroyWindow(app.window);
    }
}

void Hide() {
    if (IsWindowVisible(app.window)) {
        ShowWindow(app.window, SW_HIDE);
        app.hiddenAt = GetTickCount64();
    }
}

void Show(POINT anchor) {
    // A click on the icon deactivates the open flyout first; do not reopen it at once.
    if (GetTickCount64() - app.hiddenAt < 250) return;
    // Move to the target monitor before reading its DPI.
    SetWindowPos(app.window, nullptr, anchor.x, anchor.y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    const UINT dpi = GetDpiForWindow(app.window);
    SIZE size = {MulDiv(static_cast<int>(kWidth), dpi, 96), MulDiv(static_cast<int>(kHeight), dpi, 96)};
    RECT place = {anchor.x, anchor.y, anchor.x + size.cx, anchor.y + size.cy};
    CalculatePopupWindowPosition(&anchor, &size, TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_WORKAREA,
                                 nullptr, &place);
    SetWindowPos(app.window, HWND_TOPMOST, place.left, place.top, size.cx, size.cy, SWP_SHOWWINDOW);
    SetForegroundWindow(app.window);
    app.focus = 0;
    ApplyFrame();
}

bool AddTrayIcon() {
    NOTIFYICONDATAW data = {sizeof(data)};
    data.hWnd = app.window;
    data.uID = kTrayId;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = kTrayMessage;
    data.hIcon = app.icon;
    wcscpy_s(data.szTip, L"tinto (prototype)");
    if (!Shell_NotifyIconW(NIM_ADD, &data)) return false;
    data.uVersion = NOTIFYICON_VERSION_4;
    return Shell_NotifyIconW(NIM_SETVERSION, &data) != FALSE;
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (app.taskbarCreated != 0 && message == app.taskbarCreated) {
        AddTrayIcon();
        return 0;
    }
    switch (message) {
        case kTrayMessage: {
            const UINT event = LOWORD(lParam);
            if (event == WM_CONTEXTMENU || event == NIN_SELECT || event == NIN_KEYSELECT) {
                Show({GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)});
            }
            return 0;
        }
        case WM_PAINT:
            Paint();
            return 0;
        case WM_SIZE:
            if (app.target) app.target->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) Hide();
            return 0;
        case WM_SETTINGCHANGE:
            if (lParam && wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
                ApplyFrame();
            }
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
            const int hover = HitTest(lParam);
            if (hover != app.hover) {
                app.hover = hover;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            app.hover = -1;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP:
            Activate(HitTest(lParam));
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                Hide();
            } else if (wParam == VK_TAB || wParam == VK_LEFT || wParam == VK_RIGHT) {
                app.focus = 1 - app.focus;
                InvalidateRect(window, nullptr, FALSE);
            } else if (wParam == VK_RETURN || wParam == VK_SPACE) {
                Activate(app.focus);
            }
            return 0;
        case WM_DESTROY: {
            NOTIFYICONDATAW data = {sizeof(data)};
            data.hWnd = window;
            data.uID = kTrayId;
            Shell_NotifyIconW(NIM_DELETE, &data);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

ComPtr<IDWriteTextFormat> Font(float size, DWRITE_FONT_WEIGHT weight, bool centered) {
    ComPtr<IDWriteTextFormat> format;
    app.dwrite->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                 DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &format);
    if (format && centered) {
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    return format;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CreateMutexW(nullptr, FALSE, L"Local\\tinto-ui-spike");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, app.d2d.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(app.dwrite.GetAddressOf())))) {
        return 1;
    }
    app.title = Font(22, DWRITE_FONT_WEIGHT_BOLD, false);
    app.body = Font(13, DWRITE_FONT_WEIGHT_NORMAL, false);
    app.button = Font(13, DWRITE_FONT_WEIGHT_SEMI_BOLD, true);
    if (!app.title || !app.body || !app.button) return 1;

    WNDCLASSW windowClass = {};
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = L"tinto-ui-spike";
    RegisterClassW(&windowClass);
    app.window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, windowClass.lpszClassName,
                                 L"tinto", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!app.window) return 1;

    app.taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (FAILED(LoadIconMetric(instance, MAKEINTRESOURCEW(IDI_TINTO), LIM_SMALL, &app.icon)) ||
        !AddTrayIcon()) {
        return 1;
    }

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    DestroyIcon(app.icon);
    return 0;
}

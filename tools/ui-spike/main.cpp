// Quick capture drafts in Win32, Direct2D and DirectWrite: a tray icon that opens a flyout with
// three candidate styles over simulated data. No tinto logic here.
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cmath>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "palette.hpp"
#include "resource.h"

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' \
version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using Microsoft::WRL::ComPtr;
namespace brand = tinto::branding;

namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kTrayId = 1;
constexpr UINT_PTR kTimer = 1;
constexpr UINT kTickMs = 100;
constexpr int kVariants = 3;
const D2D1_SIZE_F kSizes[kVariants] = {{360, 482}, {340, 262}, {360, 420}};  // DIPs

enum class Theme { System, Light, Dark };
enum class Action { Variant0, Variant1, Variant2, Theme, Capture, Folder, More };
enum class Align { Left, Center, Right };

struct Button {
    D2D1_RECT_F box;
    Action action;
};

struct Palette {
    COLORREF surface, subtle, border, primary, muted, accent, onAccent, accentText, ring, hero, onHero;
};

struct App {
    HWND window = nullptr;
    HICON icon = nullptr;  // tray
    HICON mark = nullptr;  // drawn in the flyout
    UINT taskbarCreated = 0;
    ULONGLONG hiddenAt = 0;
    Theme theme = Theme::System;
    int variant = 0;
    int step = 0;  // 0 recording, 1 transcribing, 2 diarizing, 3 ready
    int ticks = 0;
    int progress = 0;
    int seconds = 18 * 60 + 42;
    int hover = -1;
    int focus = 0;
    bool keyboard = false;  // the focus ring shows only after keyboard use
    POINT anchor = {};
    std::vector<Button> buttons;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IWICImagingFactory> wic;
    std::map<std::tuple<int, int, int, bool>, ComPtr<IDWriteTextFormat>> fonts;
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

Palette Colors(bool dark) {
    using namespace brand;
    if (dark) {
        return {dark_bg_surface,   dark_bg_surface_subtle, dark_border_subtle, dark_text_primary,
                dark_text_muted,   dark_accent,            dark_text_on_accent, dark_accent_text,
                dark_focus_ring,   dark_bg_canvas,         dark_text_primary};
    }
    return {light_bg_surface,  light_bg_surface_subtle, light_border_subtle, light_text_primary,
            light_text_muted,  light_accent,            light_text_on_accent, light_accent_text,
            light_focus_ring,  light_icon_bg,           light_text_on_espresso};
}

D2D1_COLOR_F Color(COLORREF c, float alpha = 1.0f) {
    return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, alpha);
}

IDWriteTextFormat* Font(int size, DWRITE_FONT_WEIGHT weight, Align align, bool glyph) {
    auto& format = app.fonts[{size, static_cast<int>(weight), static_cast<int>(align), glyph}];
    if (!format) {
        app.dwrite->CreateTextFormat(glyph ? L"Segoe Fluent Icons" : L"Segoe UI", nullptr, weight,
                                     DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                     static_cast<float>(size), L"en-us", &format);
        if (format) {
            format->SetTextAlignment(align == Align::Center  ? DWRITE_TEXT_ALIGNMENT_CENTER
                                     : align == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                             : DWRITE_TEXT_ALIGNMENT_LEADING);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }
    return format.Get();
}

struct Canvas {
    ID2D1RenderTarget* rt;
    ID2D1SolidColorBrush* brush;
    Palette c;

    void Fill(D2D1_RECT_F box, float radius, COLORREF color, float alpha = 1.0f) {
        brush->SetColor(Color(color, alpha));
        rt->FillRoundedRectangle({box, radius, radius}, brush);
    }
    void Stroke(D2D1_RECT_F box, float radius, COLORREF color, float width) {
        brush->SetColor(Color(color));
        rt->DrawRoundedRectangle({box, radius, radius}, brush, width);
    }
    void Circle(float x, float y, float r, COLORREF color) {
        brush->SetColor(Color(color));
        rt->FillEllipse({{x, y}, r, r}, brush);
    }
    void Text(const std::wstring& text, D2D1_RECT_F box, int size, COLORREF color,
              DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL, Align align = Align::Left,
              bool glyph = false) {
        IDWriteTextFormat* format = Font(size, weight, align, glyph);
        if (!format) return;
        brush->SetColor(Color(color));
        rt->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, box, brush);
    }
    void Glyph(const wchar_t* glyph, D2D1_RECT_F box, int size, COLORREF color) {
        Text(glyph, box, size, color, DWRITE_FONT_WEIGHT_NORMAL, Align::Center, true);
    }
    // Registers a hit box and draws its hover wash and keyboard focus ring.
    void Hit(D2D1_RECT_F box, float radius, Action action) {
        const int index = static_cast<int>(app.buttons.size());
        app.buttons.push_back({box, action});
        if (app.hover == index) Fill(box, radius, c.muted, 0.14f);
        if (app.keyboard && app.focus == index) {
            Stroke({box.left - 3, box.top - 3, box.right + 3, box.bottom + 3}, radius + 3, c.ring, 2);
        }
    }
    void Mark(float x, float y, float size) {
        ComPtr<IWICBitmap> source;
        ComPtr<ID2D1Bitmap> bitmap;
        ComPtr<IWICFormatConverter> converter;
        if (FAILED(app.wic->CreateBitmapFromHICON(app.mark, &source)) ||
            FAILED(app.wic->CreateFormatConverter(&converter)) ||
            FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA,
                                         WICBitmapDitherTypeNone, nullptr, 0,
                                         WICBitmapPaletteTypeCustom)) ||
            FAILED(rt->CreateBitmapFromWicBitmap(converter.Get(), &bitmap))) {
            return;
        }
        rt->DrawBitmap(bitmap.Get(), {x, y, x + size, y + size});
    }
    void Wave(D2D1_RECT_F box, COLORREF color) {
        const float pitch = 5.0f, middle = (box.top + box.bottom) / 2;
        const float half = (box.bottom - box.top) / 2;
        const int bars = static_cast<int>((box.right - box.left) / pitch);
        const float phase = app.step == 0 ? static_cast<float>(app.ticks) : 0.0f;
        for (int i = 0; i < bars; ++i) {
            const float t = i + phase;
            const float level = std::fabs(std::sin(t * 0.19f) * std::cos(t * 0.073f) * std::sin(t * 9.2f));
            const float h = 2 + (half - 2) * level;
            Fill({box.left + i * pitch, middle - h, box.left + i * pitch + 3, middle + h}, 1.5f, color);
        }
    }
};

std::wstring Clock() {
    wchar_t text[16];
    swprintf_s(text, L"%02d:%02d:%02d", app.seconds / 3600, app.seconds / 60 % 60, app.seconds % 60);
    return text;
}

const wchar_t* StateName() {
    static const wchar_t* names[] = {L"Recording", L"Transcribing", L"Diarizing", L"Ready"};
    return names[app.step];
}

std::wstring StageState(int stage) {
    if (app.step > stage) return L"Complete";
    if (app.step < stage) return L"Waiting";
    return stage == 0 ? L"In progress" : std::to_wstring(app.progress) + L"%";
}

const wchar_t* CaptureLabel() {
    return app.step == 0 ? L"Stop recording" : app.step == 3 ? L"Start recording" : L"Finishing job\u2026";
}

const wchar_t* kMic = L"\uE720";
const wchar_t* kStop = L"\uE71A";
const wchar_t* kFolder = L"\uE8B7";
const wchar_t* kMore = L"\uE712";
const wchar_t* kCheck = L"\uE73E";

// Draft switcher and theme button, shared by the three drafts.
void Chrome(Canvas& g, float width) {
    static const wchar_t* names[] = {L"A", L"B", L"C"};
    for (int i = 0; i < kVariants; ++i) {
        const D2D1_RECT_F box = {14.0f + i * 34, 8, 44.0f + i * 34, 32};
        if (app.variant == i) g.Fill(box, 6, g.c.accent, 0.22f);
        g.Text(names[i], box, 12, app.variant == i ? g.c.accentText : g.c.muted,
               DWRITE_FONT_WEIGHT_SEMI_BOLD, Align::Center);
        g.Hit(box, 6, static_cast<Action>(i));
    }
    const D2D1_RECT_F theme = {width - 90, 8, width - 14, 32};
    g.Stroke(theme, 6, g.c.border, 1);
    g.Text(app.theme == Theme::System ? L"System" : app.theme == Theme::Light ? L"Light" : L"Dark",
           theme, 12, g.c.muted, DWRITE_FONT_WEIGHT_NORMAL, Align::Center);
    g.Hit(theme, 6, Action::Theme);
    g.Fill({0, 40, width, 41}, 0, g.c.border);
}

void Pill(Canvas& g, float right, float top, COLORREF textColor) {
    const D2D1_RECT_F box = {right - 108, top, right, top + 24};
    g.Fill(box, 12, g.c.accent, 0.18f);
    g.Circle(box.left + 14, top + 12, 3.5f, textColor);
    g.Text(StateName(), {box.left + 24, top, box.right - 6, top + 24}, 12, textColor,
           DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

void CaptureButton(Canvas& g, D2D1_RECT_F box, float radius) {
    const bool busy = app.step == 1 || app.step == 2;
    g.Fill(box, radius, busy ? g.c.subtle : g.c.accent);
    const COLORREF ink = busy ? g.c.muted : g.c.onAccent;
    const float mid = (box.left + box.right) / 2;
    g.Glyph(app.step == 0 ? kStop : kMic, {mid - 82, box.top, mid - 58, box.bottom}, 14, ink);
    g.Text(CaptureLabel(), {mid - 52, box.top, box.right, box.bottom}, 14, ink,
           DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g.Hit(box, radius, Action::Capture);
}

void Footer(Canvas& g, float width, float top) {
    const D2D1_RECT_F folder = {16, top, 160, top + 30};
    g.Glyph(kFolder, {folder.left + 4, top, folder.left + 28, top + 30}, 15, g.c.muted);
    g.Text(L"Open job folder", {folder.left + 34, top, folder.right, top + 30}, 13, g.c.primary);
    g.Hit(folder, 6, Action::Folder);
    const D2D1_RECT_F more = {width - 52, top, width - 16, top + 30};
    g.Glyph(kMore, more, 16, g.c.primary);
    g.Hit(more, 6, Action::More);
}

// A: the review.html layout. Everything visible, stage by stage.
void DraftA(Canvas& g, float w) {
    g.Mark(22, 54, 26);
    g.Text(L"tinto", {56, 52, 200, 82}, 19, g.c.primary, DWRITE_FONT_WEIGHT_BOLD);
    Pill(g, w - 22, 55, g.c.accentText);
    g.Fill({22, 94, w - 22, 95}, 0, g.c.border);
    g.Text(Clock(), {0, 104, w, 164}, 46, g.c.primary, DWRITE_FONT_WEIGHT_NORMAL, Align::Center);
    g.Text(L"Design review  \u00B7  Today, 10:30 AM", {0, 164, w, 186}, 13, g.c.muted,
           DWRITE_FONT_WEIGHT_NORMAL, Align::Center);
    g.Wave({22, 196, w - 22, 256}, g.c.accent);
    CaptureButton(g, {22, 270, w - 22, 314}, 8);
    static const wchar_t* stages[] = {L"Recording", L"Transcription", L"Diarization"};
    static const wchar_t* glyphs[] = {L"\uE720", L"\uE8A5", L"\uE716"};
    for (int i = 0; i < 3; ++i) {
        const float y = 328.0f + i * 32;
        g.Glyph(glyphs[i], {22, y, 44, y + 30}, 15, app.step >= i ? g.c.accentText : g.c.muted);
        g.Text(stages[i], {54, y, 220, y + 30}, 13, g.c.primary);
        g.Text(StageState(i), {200, y, w - 22, y + 30}, 12, g.c.muted, DWRITE_FONT_WEIGHT_NORMAL,
               Align::Right);
    }
    g.Fill({22, 432, w - 22, 433}, 0, g.c.border);
    Footer(g, w, 442);
}

// B: compact, close to Windows quick settings.
void DraftB(Canvas& g, float w) {
    const D2D1_RECT_F round = {18, 58, 74, 114};
    const bool busy = app.step == 1 || app.step == 2;
    g.Circle(46, 86, 28, busy ? g.c.subtle : g.c.accent);
    g.Glyph(app.step == 0 ? kStop : kMic, round, 20, busy ? g.c.muted : g.c.onAccent);
    g.Hit(round, 28, Action::Capture);
    g.Text(Clock(), {90, 56, 260, 92}, 27, g.c.primary, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g.Text(std::wstring(StateName()) + L"  \u00B7  Design review", {90, 92, w - 18, 114}, 12, g.c.muted);
    const D2D1_RECT_F more = {w - 50, 60, w - 16, 90};
    g.Glyph(kMore, more, 16, g.c.primary);
    g.Hit(more, 6, Action::More);
    g.Wave({18, 126, w - 18, 160}, g.c.accent);
    static const wchar_t* stages[] = {L"Record", L"Transcribe", L"Speakers"};
    const float span = (w - 36 - 16) / 3;
    for (int i = 0; i < 3; ++i) {
        const float x = 18 + i * (span + 8);
        g.Fill({x, 172, x + span, 177}, 2.5f, g.c.subtle);
        const float done = app.step > i ? 1.0f : app.step < i ? 0.0f : i == 0 ? 1.0f : app.progress / 100.0f;
        if (done > 0) g.Fill({x, 172, x + span * done, 177}, 2.5f, g.c.accent);
        g.Text(stages[i], {x, 180, x + span, 200}, 11, g.c.muted);
    }
    g.Fill({18, 212, w - 18, 213}, 0, g.c.border);
    const D2D1_RECT_F folder = {14, 222, w - 14, 252};
    g.Glyph(kFolder, {20, 222, 44, 252}, 15, g.c.muted);
    g.Text(L"Open job folder", {50, 222, w - 20, 252}, 13, g.c.primary);
    g.Hit(folder, 6, Action::Folder);
}

// C: branded espresso header and a horizontal stepper.
void DraftC(Canvas& g, float w) {
    g.Fill({0, 41, w, 216}, 0, g.c.hero);
    g.Mark(22, 56, 22);
    g.Text(L"tinto", {52, 52, 200, 82}, 16, g.c.onHero, DWRITE_FONT_WEIGHT_BOLD);
    Pill(g, w - 22, 55, brand::dark_accent_text);
    g.Text(Clock(), {20, 88, w - 20, 142}, 44, g.c.onHero, DWRITE_FONT_WEIGHT_LIGHT);
    g.Text(L"Design review  \u00B7  Today, 10:30 AM", {22, 140, w - 22, 160}, 12, brand::dark_text_muted);
    g.Wave({22, 168, w - 22, 206}, brand::dark_accent);
    static const wchar_t* stages[] = {L"Recording", L"Transcript", L"Speakers"};
    const float xs[] = {62, w / 2, w - 62};
    for (int i = 0; i < 2; ++i) {
        g.Fill({xs[i] + 18, 241, xs[i + 1] - 18, 243}, 1, app.step > i ? g.c.accent : g.c.border);
    }
    for (int i = 0; i < 3; ++i) {
        const bool reached = app.step >= i;
        g.Circle(xs[i], 242, 14, reached ? g.c.accent : g.c.subtle);
        if (app.step > i) {
            g.Glyph(kCheck, {xs[i] - 14, 228, xs[i] + 14, 256}, 13, g.c.onAccent);
        } else {
            g.Text(std::to_wstring(i + 1), {xs[i] - 14, 228, xs[i] + 14, 256}, 12,
                   reached ? g.c.onAccent : g.c.muted, DWRITE_FONT_WEIGHT_SEMI_BOLD, Align::Center);
        }
        g.Text(stages[i], {xs[i] - 50, 260, xs[i] + 50, 280}, 12, reached ? g.c.primary : g.c.muted,
               DWRITE_FONT_WEIGHT_NORMAL, Align::Center);
        g.Text(StageState(i), {xs[i] - 50, 278, xs[i] + 50, 296}, 11, g.c.muted,
               DWRITE_FONT_WEIGHT_NORMAL, Align::Center);
    }
    CaptureButton(g, {22, 312, w - 22, 358}, 23);
    Footer(g, w, 376);
}

void Draw(ID2D1RenderTarget* rt, bool dark) {
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0), &brush))) return;
    Canvas g = {rt, brush.Get(), Colors(dark)};
    const D2D1_SIZE_F size = kSizes[app.variant];
    app.buttons.clear();
    g.Fill({0, 0, size.width, size.height}, 0, g.c.surface);
    Chrome(g, size.width);
    if (app.variant == 0) DraftA(g, size.width);
    if (app.variant == 1) DraftB(g, size.width);
    if (app.variant == 2) DraftC(g, size.width);
}

void Redraw() { InvalidateRect(app.window, nullptr, FALSE); }

void ApplyFrame() {
    const BOOL dark = IsDark();
    DwmSetWindowAttribute(app.window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(app.window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    Redraw();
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
    if (app.target) {
        app.target->SetDpi(dpi, dpi);
        app.target->BeginDraw();
        Draw(app.target.Get(), IsDark());
        if (app.target->EndDraw() == D2DERR_RECREATE_TARGET) {
            app.target.Reset();
            Redraw();
        }
    }
    EndPaint(app.window, &ps);
}

// Sizes the flyout for the current draft, next to the anchor point.
void Place() {
    const UINT dpi = GetDpiForWindow(app.window);
    const D2D1_SIZE_F d = kSizes[app.variant];
    SIZE size = {MulDiv(static_cast<int>(d.width), dpi, 96), MulDiv(static_cast<int>(d.height), dpi, 96)};
    RECT place = {app.anchor.x, app.anchor.y, app.anchor.x + size.cx, app.anchor.y + size.cy};
    CalculatePopupWindowPosition(&app.anchor, &size, TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_WORKAREA,
                                 nullptr, &place);
    SetWindowPos(app.window, HWND_TOPMOST, place.left, place.top, size.cx, size.cy, SWP_SHOWWINDOW);
}

void Hide() {
    if (IsWindowVisible(app.window)) {
        KillTimer(app.window, kTimer);
        ShowWindow(app.window, SW_HIDE);
        app.hiddenAt = GetTickCount64();
    }
}

void Show(POINT anchor) {
    // A click on the icon deactivates the open flyout first; do not reopen it at once.
    if (GetTickCount64() - app.hiddenAt < 250) return;
    app.anchor = anchor;
    app.keyboard = false;
    app.focus = 0;
    app.hover = -1;
    // Move to the target monitor before reading its DPI.
    SetWindowPos(app.window, nullptr, anchor.x, anchor.y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Place();
    SetForegroundWindow(app.window);
    SetTimer(app.window, kTimer, kTickMs, nullptr);
    ApplyFrame();
}

// The simulation advances only while the flyout is visible.
void Tick() {
    ++app.ticks;
    if (app.step == 0) {
        if (app.ticks % (1000 / kTickMs) == 0) ++app.seconds;
    } else if (app.step < 3) {
        app.progress += 3;
        if (app.progress >= 100) {
            app.progress = 0;
            ++app.step;
        }
    } else {
        return;
    }
    Redraw();
}

void Menu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"Rename job\u2026 (not wired)");
    AppendMenuW(menu, MF_STRING, 2, L"Open folder (not wired)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 3, L"Quit tinto tray");
    POINT point;
    GetCursorPos(&point);
    const int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_BOTTOMALIGN, point.x,
                                      point.y, 0, app.window, nullptr);
    DestroyMenu(menu);
    if (chosen == 3) DestroyWindow(app.window);
}

void Activate(int index) {
    if (index < 0 || index >= static_cast<int>(app.buttons.size())) return;
    const Action action = app.buttons[index].action;
    switch (action) {
        case Action::Variant0:
        case Action::Variant1:
        case Action::Variant2:
            app.variant = static_cast<int>(action);
            app.target.Reset();
            Place();
            break;
        case Action::Theme:
            app.theme = static_cast<Theme>((static_cast<int>(app.theme) + 1) % 3);
            ApplyFrame();
            break;
        case Action::Capture:
            if (app.step == 0) {
                app.step = 1;
                app.progress = 0;
            } else if (app.step == 3) {
                app.step = 0;
                app.seconds = 0;
            }
            break;
        case Action::Folder:
            break;
        case Action::More:
            Menu();
            return;
    }
    Redraw();
}

int HitTest(LPARAM point) {
    const float scale = GetDpiForWindow(app.window) / 96.0f;
    const float x = GET_X_LPARAM(point) / scale, y = GET_Y_LPARAM(point) / scale;
    for (int i = 0; i < static_cast<int>(app.buttons.size()); ++i) {
        const D2D1_RECT_F& box = app.buttons[i].box;
        if (x >= box.left && x <= box.right && y >= box.top && y <= box.bottom) return i;
    }
    return -1;
}

// Writes the three drafts side by side to a PNG, so a layout can be reviewed without a desktop.
HRESULT RenderSheet(const std::wstring& path, bool dark) {
    const UINT width = 1140 * 3 / 2, height = 502 * 3 / 2;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> rt;
    HRESULT hr = app.wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA,
                                       WICBitmapCacheOnDemand, &bitmap);
    if (FAILED(hr)) return hr;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = props.dpiY = 144;
    hr = app.d2d->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt);
    if (FAILED(hr)) return hr;
    rt->BeginDraw();
    rt->Clear(Color(dark ? brand::dark_border_strong : brand::light_border_strong));
    float x = 10;
    for (int i = 0; i < kVariants; ++i) {
        app.variant = i;
        app.step = i == 0 ? 0 : i == 1 ? 1 : 2;
        app.progress = 62;
        rt->SetTransform(D2D1::Matrix3x2F::Translation(x, 10));
        rt->PushAxisAlignedClip({0, 0, kSizes[i].width, kSizes[i].height}, D2D1_ANTIALIAS_MODE_ALIASED);
        Draw(rt.Get(), dark);
        rt->PopAxisAlignedClip();
        x += kSizes[i].width + 20;
    }
    hr = rt->EndDraw();
    if (FAILED(hr)) return hr;

    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(hr = app.wic->CreateStream(&stream)) ||
        FAILED(hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
        FAILED(hr = app.wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(hr = encoder->CreateNewFrame(&frame, nullptr)) ||
        FAILED(hr = frame->Initialize(nullptr)) ||
        FAILED(hr = frame->WriteSource(bitmap.Get(), nullptr)) || FAILED(hr = frame->Commit())) {
        return hr;
    }
    return encoder->Commit();
}

// The tray icon has no background, so it follows the taskbar theme, not the panel override.
bool LoadTrayIcon() {
    HICON icon = nullptr;
    const int id = SystemUsesDark() ? IDI_TRAY_ON_DARK : IDI_TRAY_ON_LIGHT;
    if (FAILED(LoadIconMetric(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), LIM_SMALL, &icon))) {
        return false;
    }
    if (app.icon) DestroyIcon(app.icon);
    app.icon = icon;
    return true;
}

void UpdateTrayIcon() {
    if (!LoadTrayIcon()) return;
    NOTIFYICONDATAW data = {sizeof(data)};
    data.hWnd = app.window;
    data.uID = kTrayId;
    data.uFlags = NIF_ICON;
    data.hIcon = app.icon;
    Shell_NotifyIconW(NIM_MODIFY, &data);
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
                UpdateTrayIcon();
                ApplyFrame();
            }
            return 0;
        case WM_TIMER:
            Tick();
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
            const int hover = HitTest(lParam);
            if (hover != app.hover) {
                app.hover = hover;
                Redraw();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            app.hover = -1;
            Redraw();
            return 0;
        case WM_LBUTTONUP:
            app.keyboard = false;
            Activate(HitTest(lParam));
            return 0;
        case WM_KEYDOWN: {
            const int count = static_cast<int>(app.buttons.size());
            if (wParam == VK_ESCAPE) {
                Hide();
            } else if (count > 0 && (wParam == VK_TAB || wParam == VK_LEFT || wParam == VK_RIGHT)) {
                const bool back = wParam == VK_LEFT || (wParam == VK_TAB && GetKeyState(VK_SHIFT) < 0);
                app.focus = app.keyboard ? (app.focus + (back ? count - 1 : 1)) % count : 0;
                app.keyboard = true;
                Redraw();
            } else if (app.keyboard && (wParam == VK_RETURN || wParam == VK_SPACE)) {
                Activate(app.focus);
            }
            return 0;
        }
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

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&app.wic))) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, app.d2d.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(app.dwrite.GetAddressOf()))) ||
        FAILED(LoadIconMetric(instance, MAKEINTRESOURCEW(IDI_TINTO), LIM_LARGE, &app.mark))) {
        return 1;
    }

    // --render <directory>: write the draft sheets and exit.
    const std::wstring arguments = commandLine;
    if (arguments.rfind(L"--render ", 0) == 0) {
        const std::wstring directory = arguments.substr(9);
        HRESULT hr = RenderSheet(directory + L"\\drafts-light.png", false);
        if (SUCCEEDED(hr)) hr = RenderSheet(directory + L"\\drafts-dark.png", true);
        return static_cast<int>(hr);
    }

    CreateMutexW(nullptr, FALSE, L"Local\\tinto-ui-drafts");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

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
    if (!LoadTrayIcon() || !AddTrayIcon()) {
        return 1;
    }

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    DestroyIcon(app.icon);
    DestroyIcon(app.mark);
    return 0;
}

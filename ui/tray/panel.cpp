#include "panel.hpp"

#include <algorithm>
#include <cmath>

#include "palette.hpp"

using Microsoft::WRL::ComPtr;
namespace brand = tinto::branding;

namespace tinto::tray {

namespace {

constexpr float kWidth = 340.0f;
constexpr float kHeight = 262.0f;
constexpr float kMessageHeight = 46.0f;

const wchar_t* const kMic = L"\uE720";
const wchar_t* const kStop = L"\uE71A";
const wchar_t* const kFolder = L"\uE8B7";
const wchar_t* const kMore = L"\uE712";

struct Palette {
  COLORREF surface, subtle, border, primary, muted, accent, on_accent, accent_text, ring;
};

Palette Colors(bool dark) {
  using namespace brand;
  if (HighContrast()) {
    const COLORREF window = GetSysColor(COLOR_WINDOW), text = GetSysColor(COLOR_WINDOWTEXT);
    const COLORREF highlight = GetSysColor(COLOR_HIGHLIGHT);
    return {window, window, text, text, text, highlight, GetSysColor(COLOR_HIGHLIGHTTEXT), text,
            highlight};
  }
  if (dark) {
    return {dark_bg_surface, dark_bg_surface_subtle, dark_border_subtle,  dark_text_primary,
            dark_text_muted, dark_accent,            dark_text_on_accent, dark_accent_text,
            dark_focus_ring};
  }
  return {light_bg_surface, light_bg_surface_subtle, light_border_subtle,  light_text_primary,
          light_text_muted, light_accent,            light_text_on_accent, light_accent_text,
          light_focus_ring};
}

D2D1_COLOR_F Color(COLORREF c, float alpha = 1.0f) {
  return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, alpha);
}

bool Active(client::Phase phase) {
  return phase == client::Phase::kRecording || phase == client::Phase::kStopping;
}

// Disabled while the capture or its job is finishing; the menu still offers a new recording.
bool CaptureEnabled(client::Phase phase) {
  return phase != client::Phase::kStarting && phase != client::Phase::kStopping &&
         phase != client::Phase::kTranscribing && phase != client::Phase::kDiarizing;
}

}  // namespace

const wchar_t* ToString(Theme theme) {
  return theme == Theme::System ? L"System" : theme == Theme::Light ? L"Light" : L"Dark";
}

bool SystemUsesDark() {
  DWORD light = 1, size = sizeof(light);
  RegGetValueW(HKEY_CURRENT_USER,
               L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
               L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
  return light == 0;
}

bool HighContrast() {
  HIGHCONTRASTW info = {sizeof(info)};
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(info), &info, 0) &&
         (info.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

std::wstring PhaseName(client::Phase phase) {
  const char* text = client::ToString(phase);
  const int size = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
  std::wstring out(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text, -1, out.data(), size);
  out.pop_back();
  return out;
}

D2D1_SIZE_F PanelSize(const PanelModel& model) {
  return {kWidth, model.message.empty() ? kHeight : kHeight + kMessageHeight};
}

std::vector<Hit> PanelHits(const PanelModel& model) {
  const bool stop = Active(model.phase);
  return {
      {Button::Capture, {18, 58, 74, 114}, 28, stop ? L"Stop recording" : L"Start recording",
       CaptureEnabled(model.phase)},
      {Button::More, {kWidth - 50, 60, kWidth - 16, 90}, 6, L"More options", true},
      {Button::Folder, {14, 222, kWidth - 14, 252}, 6, L"Open job folder", model.has_job},
      {Button::Theme, {kWidth - 90, 8, kWidth - 14, 32}, 6,
       std::wstring(L"Theme: ") + ToString(model.theme), true},
  };
}

struct Painter::Canvas {
  Painter& painter;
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
            DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING, bool glyph = false,
            bool wrap = false) {
    IDWriteTextFormat* format = painter.Font(size, weight, align, glyph, wrap);
    if (!format) return;
    brush->SetColor(Color(color));
    rt->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, box, brush,
                 D2D1_DRAW_TEXT_OPTIONS_CLIP);
  }
  void Glyph(const wchar_t* glyph, D2D1_RECT_F box, int size, COLORREF color) {
    Text(glyph, box, size, color, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, true);
  }
  void Mark(float x, float y, float size) {
    ComPtr<IWICBitmap> source;
    ComPtr<ID2D1Bitmap> bitmap;
    ComPtr<IWICFormatConverter> converter;
    if (!painter.mark_ ||
        FAILED(painter.wic_->CreateBitmapFromHICON(painter.mark_, &source)) ||
        FAILED(painter.wic_->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom)) ||
        FAILED(rt->CreateBitmapFromWicBitmap(converter.Get(), &bitmap))) {
      return;
    }
    rt->DrawBitmap(bitmap.Get(), {x, y, x + size, y + size});
  }
  // One bar per column from the smallest to the largest sample, `offset` into the column so the
  // two sources sit side by side. The square root lifts quiet speech so that it stays visible.
  void Wave(D2D1_RECT_F box, const std::vector<client::Column>& columns, COLORREF color,
            float offset) {
    const float middle = (box.top + box.bottom) / 2;
    const float half = (box.bottom - box.top) / 2;
    const float pitch = (box.right - box.left) / kWaveColumns;
    const auto scale = [half](float v) {
      return half * std::sqrt(std::min(std::fabs(v), 1.0f));
    };
    for (std::size_t i = 0; i < kWaveColumns; ++i) {
      const client::Column column = i < columns.size() ? columns[i] : client::Column{};
      const float x = box.left + i * pitch + offset;
      Fill({x, middle - std::max(scale(column.high), 0.65f), x + 1.3f,
            middle + std::max(scale(column.low), 0.65f)},
           0.65f, color);
    }
  }
};

bool Painter::Init(HICON mark) {
  mark_ = mark;
  return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&wic_))) &&
         SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf())) &&
         SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())));
}

IDWriteTextFormat* Painter::Font(int size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                                 bool glyph, bool wrap) {
  auto& format = fonts_[{size, static_cast<int>(weight), static_cast<int>(align), glyph, wrap}];
  if (!format) {
    dwrite_->CreateTextFormat(glyph ? L"Segoe Fluent Icons" : L"Segoe UI", nullptr, weight,
                              DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                              static_cast<float>(size), L"en-us", &format);
    if (format) {
      format->SetTextAlignment(align);
      format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      if (!wrap) {
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        ComPtr<IDWriteInlineObject> ellipsis;
        const DWRITE_TRIMMING trimming = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(format.Get(), &ellipsis))) {
          format->SetTrimming(&trimming, ellipsis.Get());
        }
      }
    }
  }
  return format.Get();
}

void Painter::Draw(ID2D1RenderTarget* rt, const PanelModel& model, bool dark, int hover,
                   int focus) {
  ComPtr<ID2D1SolidColorBrush> brush;
  if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0), &brush))) return;
  Canvas g = {*this, rt, brush.Get(), Colors(dark)};
  const float w = kWidth;
  const D2D1_SIZE_F size = PanelSize(model);
  const auto hits = PanelHits(model);
  g.Fill({0, 0, size.width, size.height}, 0, g.c.surface);

  // Header.
  g.Mark(16, 10, 20);
  g.Text(L"tinto", {42, 8, 160, 32}, 14, g.c.primary, DWRITE_FONT_WEIGHT_BOLD);
  const D2D1_RECT_F theme = hits[3].box;
  g.Stroke(theme, 6, g.c.border, 1);
  g.Text(ToString(model.theme), theme, 12, g.c.muted, DWRITE_FONT_WEIGHT_NORMAL,
         DWRITE_TEXT_ALIGNMENT_CENTER);
  g.Fill({0, 40, w, 41}, 0, g.c.border);

  // Capture button, clock and state.
  const bool enabled = hits[0].enabled;
  g.Circle(46, 86, 28, enabled ? g.c.accent : g.c.subtle);
  if (!enabled && HighContrast()) g.Stroke(hits[0].box, 28, g.c.border, 1);
  g.Glyph(Active(model.phase) || model.phase == client::Phase::kStarting ? kStop : kMic,
          hits[0].box, 20, enabled ? g.c.on_accent : g.c.muted);
  g.Text(model.clock, {90, 56, 260, 92}, 27, g.c.primary, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  g.Text(model.subtitle, {90, 92, w - 18, 114}, 12, g.c.muted);
  g.Glyph(kMore, hits[1].box, 16, g.c.primary);

  // Live signal of each source: microphone in the accent color, system audio in gray.
  const D2D1_RECT_F wave = {18, 126, w - 18, 160};
  g.Wave(wave, model.microphone, g.c.accent, 0.0f);
  g.Wave(wave, model.system, g.c.muted, 1.45f);

  // Stages.
  static const wchar_t* const names[] = {L"Record", L"Transcribe", L"Speakers"};
  const float span = (w - 36 - 16) / 3;
  for (int i = 0; i < 3; ++i) {
    const client::StageBar& stage = model.stages[i];
    const float x = 18 + i * (span + 8);
    g.Fill({x, 172, x + span, 177}, 2.5f, g.c.subtle);
    if (HighContrast()) g.Stroke({x, 172, x + span, 177}, 2.5f, g.c.border, 1);
    const float done =
        i == 0 && stage.running ? 1.0f : static_cast<float>(stage.fraction);
    if (done > 0) {
      g.Fill({x, 172, x + span * done, 177}, 2.5f,
             stage.failed || stage.paused ? g.c.muted : g.c.accent);
    }
    std::wstring label = names[i];
    if (stage.failed) {
      label += L" failed";
    } else if (stage.paused) {
      label += L" paused";
    } else if (i > 0 && stage.running) {
      label += L" " + std::to_wstring(static_cast<int>(stage.fraction * 100)) + L"%";
    }
    g.Text(label, {x, 180, x + span, 200}, 11, stage.failed ? g.c.accent_text : g.c.muted);
  }

  g.Fill({18, 212, w - 18, 213}, 0, g.c.border);
  const COLORREF folder_ink = model.has_job ? g.c.primary : g.c.muted;
  g.Glyph(kFolder, {20, 222, 44, 252}, 15, g.c.muted);
  g.Text(L"Open job folder", {50, 222, w - 20, 252}, 13, folder_ink);
  if (!model.message.empty()) {
    g.Fill({18, 260, w - 18, 261}, 0, g.c.border);
    g.Text(model.message, {18, 264, w - 18, size.height - 6}, 11, g.c.accent_text,
           DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, false, true);
  }

  // Hover wash and keyboard focus ring.
  for (int i = 0; i < static_cast<int>(hits.size()); ++i) {
    const Hit& hit = hits[i];
    if (hover == i && hit.enabled) g.Fill(hit.box, hit.radius, g.c.muted, 0.14f);
    if (focus == i) {
      g.Stroke({hit.box.left - 3, hit.box.top - 3, hit.box.right + 3, hit.box.bottom + 3},
               hit.radius + 3, g.c.ring, 2);
    }
  }
}

HRESULT Painter::RenderSheet(const std::wstring& path, const std::vector<PanelModel>& models,
                             bool dark) {
  float width = 10, height = 0;
  for (const auto& model : models) {
    width += PanelSize(model).width + 10;
    height = std::max(height, PanelSize(model).height + 20);
  }
  ComPtr<IWICBitmap> bitmap;
  ComPtr<ID2D1RenderTarget> rt;
  HRESULT hr = wic_->CreateBitmap(static_cast<UINT>(width * 1.5f), static_cast<UINT>(height * 1.5f),
                                  GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bitmap);
  if (FAILED(hr)) return hr;
  D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
  props.dpiX = props.dpiY = 144;
  if (FAILED(hr = d2d_->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt))) return hr;
  rt->BeginDraw();
  rt->Clear(Color(dark ? brand::dark_border_strong : brand::light_border_strong));
  float x = 10;
  for (const auto& model : models) {
    const D2D1_SIZE_F size = PanelSize(model);
    rt->SetTransform(D2D1::Matrix3x2F::Translation(x, 10));
    rt->PushAxisAlignedClip({0, 0, size.width, size.height}, D2D1_ANTIALIAS_MODE_ALIASED);
    Draw(rt.Get(), model, dark, -1, -1);
    rt->PopAxisAlignedClip();
    x += size.width + 10;
  }
  if (FAILED(hr = rt->EndDraw())) return hr;

  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapEncoder> encoder;
  ComPtr<IWICBitmapFrameEncode> frame;
  if (FAILED(hr = wic_->CreateStream(&stream)) ||
      FAILED(hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
      FAILED(hr = wic_->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
      FAILED(hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
      FAILED(hr = encoder->CreateNewFrame(&frame, nullptr)) ||
      FAILED(hr = frame->Initialize(nullptr)) ||
      FAILED(hr = frame->WriteSource(bitmap.Get(), nullptr)) || FAILED(hr = frame->Commit())) {
    return hr;
  }
  return encoder->Commit();
}

}  // namespace tinto::tray

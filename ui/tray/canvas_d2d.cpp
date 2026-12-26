#include "canvas_d2d.hpp"

#include <algorithm>
#include <cmath>

#include "palette.hpp"

using Microsoft::WRL::ComPtr;
namespace brand = tinto::branding;

namespace tinto::tray {

namespace {

D2D1_COLOR_F Color(COLORREF c, float alpha = 1.0f) {
  return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, alpha);
}

D2D1_RECT_F Box(Rect box) { return {box.left, box.top, box.right, box.bottom}; }

// Segoe Fluent Icons code points.
const wchar_t* GlyphOf(Icon icon) {
  switch (icon) {
    case Icon::kStop: return L"\uE71A";
    case Icon::kPlay: return L"\uE768";
    case Icon::kFolder: return L"\uE8B7";
    case Icon::kEdit: return L"\uE70F";
    case Icon::kList: return L"\uE8FD";
    case Icon::kTrash: return L"\uE74D";
    case Icon::kGear: return L"\uE713";
    case Icon::kHealth: return L"\uE9D9";
    case Icon::kHelp: return L"\uE897";
    case Icon::kTheme: return L"\uE793";
    case Icon::kPower: return L"\uE7E8";
    case Icon::kBack: return L"\uE72B";
    case Icon::kChevronRight: return L"\uE76C";
    case Icon::kChevronDown: return L"\uE70D";
    case Icon::kCheck: return L"\uE73E";
    case Icon::kDoc: return L"\uE8A5";
    case Icon::kPeople: return L"\uE716";
    case Icon::kSliders: return L"\uE9E9";
    case Icon::kChevronUp: return L"\uE70E";
    case Icon::kCopy: return L"\uE8C8";
    case Icon::kLink: return L"\uE71B";
    case Icon::kUndo: return L"\uE7A7";
    default: return L"";  // wave and record are composed by the widgets; mark and cross are drawn
  }
}

}  // namespace

COLORREF ToneColor(Tone tone, bool dark) {
  if (HighContrast()) {
    switch (tone) {
      case Tone::kSurface:
      case Tone::kSubtle:
      case Tone::kCanvas:
      case Tone::kOnError:
        return GetSysColor(COLOR_WINDOW);
      case Tone::kAccent:
      case Tone::kRing:
        return GetSysColor(COLOR_HIGHLIGHT);
      case Tone::kOnAccent:
        return GetSysColor(COLOR_HIGHLIGHTTEXT);
      case Tone::kDisabled:
        return GetSysColor(COLOR_GRAYTEXT);
      case Tone::kShadow:
        return RGB(0, 0, 0);
      default:
        return GetSysColor(COLOR_WINDOWTEXT);
    }
  }
#define TINTO_PICK(name) (dark ? brand::dark_##name : brand::light_##name)
  switch (tone) {
    case Tone::kSurface:
      return TINTO_PICK(bg_surface);
    case Tone::kSubtle:
      return TINTO_PICK(bg_surface_subtle);
    case Tone::kCanvas:
      return TINTO_PICK(bg_canvas);
    case Tone::kBorder:
      return TINTO_PICK(border_subtle);
    case Tone::kBorderStrong:
      return TINTO_PICK(border_strong);
    case Tone::kText:
      return TINTO_PICK(text_primary);
    case Tone::kMuted:
    case Tone::kDisabled:
      return TINTO_PICK(text_muted);
    case Tone::kAccent:
      return TINTO_PICK(accent);
    case Tone::kOnAccent:
      return TINTO_PICK(text_on_accent);
    case Tone::kAccentText:
      return TINTO_PICK(accent_text);
    case Tone::kMark:  // the plain accent is too faint for small marks on light
      return dark ? brand::dark_accent : brand::light_accent_text;
    case Tone::kRing:
      return TINTO_PICK(focus_ring);
    case Tone::kError:
      return TINTO_PICK(error);
    case Tone::kOnError:
      return TINTO_PICK(on_error);
    case Tone::kShadow:
      break;
  }
#undef TINTO_PICK
  return RGB(0, 0, 0);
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

// Without a render target every drawing call does nothing; text is still measured.
class Surface::Canvas : public ICanvas {
 public:
  Canvas(Surface& surface, ID2D1RenderTarget* target, bool dark)
      : surface_(surface), rt_(target), dark_(dark) {
    if (rt_ && FAILED(rt_->CreateSolidColorBrush(D2D1::ColorF(0), &brush_))) rt_ = nullptr;
  }

  void Fill(Rect box, float radius, Tone tone, float alpha) override {
    if (!Use(tone, alpha)) return;
    rt_->FillRoundedRectangle({Box(box), radius, radius}, brush_.Get());
  }
  void Stroke(Rect box, float radius, Tone tone, float width) override {
    if (!Use(tone)) return;
    rt_->DrawRoundedRectangle({Box(box), radius, radius}, brush_.Get(), width);
  }
  void Circle(float x, float y, float radius, Tone tone, float stroke) override {
    if (!Use(tone)) return;
    if (stroke > 0) {
      rt_->DrawEllipse({{x, y}, radius, radius}, brush_.Get(), stroke);
    } else {
      rt_->FillEllipse({{x, y}, radius, radius}, brush_.Get());
    }
  }
  void Text(const std::string& text, Rect box, TextStyle style, Tone tone) override {
    IDWriteTextFormat* format = surface_.Font(style, false);
    if (!format || !Use(tone)) return;
    const std::wstring wide = Widen(text);
    rt_->DrawText(wide.c_str(), static_cast<UINT32>(wide.size()), format, Box(box), brush_.Get(),
                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
  }
  float TextWidth(const std::string& text, int size, bool bold) override {
    IDWriteTextFormat* format = surface_.Font({size, bold}, false);
    const std::wstring wide = Widen(text);
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics{};
    if (format && SUCCEEDED(surface_.dwrite_->CreateTextLayout(
                      wide.c_str(), static_cast<UINT32>(wide.size()), format, 1000, 40,
                      &layout))) {
      layout->GetMetrics(&metrics);
    }
    return std::ceil(metrics.widthIncludingTrailingWhitespace) + 1;
  }
  float TextHeight(const std::string& text, float width, int size, bool bold) override {
    IDWriteTextFormat* format = surface_.Font({size, bold, Align::kLeft, true}, false);
    const std::wstring wide = Widen(text);
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics{};
    if (format && SUCCEEDED(surface_.dwrite_->CreateTextLayout(
                      wide.c_str(), static_cast<UINT32>(wide.size()), format, width, 1000,
                      &layout))) {
      layout->GetMetrics(&metrics);
    }
    return std::ceil(metrics.height);
  }
  void Glyph(Icon icon, Rect box, int size, Tone tone) override {
    const float x = (box.left + box.right) / 2, y = (box.top + box.bottom) / 2;
    const float half = size / 2.0f;
    if (icon == Icon::kMark) {
      Mark(x - half, y - half, static_cast<float>(size));
    } else if (icon == Icon::kCross) {
      if (!Use(tone)) return;
      const float r = size * 0.42f;
      rt_->DrawLine({x - r, y - r}, {x + r, y + r}, brush_.Get(), 2);
      rt_->DrawLine({x - r, y + r}, {x + r, y - r}, brush_.Get(), 2);
    } else {
      IDWriteTextFormat* format = surface_.Font({size, false, Align::kCenter}, true);
      const wchar_t* glyph = GlyphOf(icon);
      if (!format || !Use(tone)) return;
      rt_->DrawText(glyph, static_cast<UINT32>(wcslen(glyph)), format, Box(box), brush_.Get(),
                    D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
  }

 private:
  bool Use(Tone tone, float alpha = 1.0f) {
    if (rt_) brush_->SetColor(Color(ToneColor(tone, dark_), alpha));
    return rt_ != nullptr;
  }
  void Mark(float x, float y, float size) {
    ComPtr<IWICBitmap> source;
    ComPtr<ID2D1Bitmap> bitmap;
    ComPtr<IWICFormatConverter> converter;
    if (!rt_ || !surface_.mark_ ||
        FAILED(surface_.wic_->CreateBitmapFromHICON(surface_.mark_, &source)) ||
        FAILED(surface_.wic_->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom)) ||
        FAILED(rt_->CreateBitmapFromWicBitmap(converter.Get(), &bitmap))) {
      return;
    }
    rt_->DrawBitmap(bitmap.Get(), {x, y, x + size, y + size});
    // The icon's container has the color of the dark panel.
    if (dark_ && brand::dark_has_icon_border && !HighContrast()) {
      const float radius = size * brand::core_icon_radius;
      brush_->SetColor(Color(brand::dark_icon_border));
      rt_->DrawRoundedRectangle(
          {{x + 0.5f, y + 0.5f, x + size - 0.5f, y + size - 0.5f}, radius, radius}, brush_.Get(),
          1);
    }
  }

  Surface& surface_;
  ID2D1RenderTarget* rt_;
  ComPtr<ID2D1SolidColorBrush> brush_;
  bool dark_;
};

bool Surface::Init(HICON mark) {
  mark_ = mark;
  return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&wic_))) &&
         SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf())) &&
         SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())));
}

IDWriteTextFormat* Surface::Font(const TextStyle& style, bool glyph) {
  auto& format =
      fonts_[{style.size, style.bold, static_cast<int>(style.align), glyph, style.wrap}];
  if (!format) {
    dwrite_->CreateTextFormat(
        glyph ? L"Segoe Fluent Icons" : L"Segoe UI", nullptr,
        style.bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, static_cast<float>(style.size),
        L"en-us", &format);
    if (format) {
      format->SetTextAlignment(style.align == Align::kCenter  ? DWRITE_TEXT_ALIGNMENT_CENTER
                               : style.align == Align::kRight ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                              : DWRITE_TEXT_ALIGNMENT_LEADING);
      format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      if (!style.wrap) {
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

void Surface::Measure(const Paint& paint) {
  Canvas canvas(*this, nullptr, false);
  paint(canvas);
}

bool Surface::Draw(HWND window, float dpi, bool dark, const Paint& paint) {
  if (!target_) {
    RECT rc;
    GetClientRect(window, &rc);
    d2d_->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(window, D2D1::SizeU(rc.right, rc.bottom)), &target_);
  }
  if (!target_) return true;
  target_->SetDpi(dpi, dpi);
  target_->BeginDraw();
  {
    Canvas canvas(*this, target_.Get(), dark);
    paint(canvas);
  }
  if (target_->EndDraw() != D2DERR_RECREATE_TARGET) return true;
  target_.Reset();
  return false;
}

void Surface::Resize(UINT width, UINT height) {
  if (target_) target_->Resize(D2D1::SizeU(width, height));
}

HRESULT Surface::RenderSheet(const std::wstring& path, const std::vector<Cell>& cells, int columns,
                             bool dark) {
  constexpr float kGap = 14, kScale = 1.25f;
  Size cell;
  for (const auto& item : cells) {
    cell.width = std::max(cell.width, item.size.width);
    cell.height = std::max(cell.height, item.size.height);
  }
  const int rows = (static_cast<int>(cells.size()) + columns - 1) / columns;
  const float width = columns * (cell.width + kGap) + kGap;
  const float height = rows * (cell.height + kGap) + kGap;
  ComPtr<IWICBitmap> bitmap;
  ComPtr<ID2D1RenderTarget> rt;
  HRESULT hr = wic_->CreateBitmap(static_cast<UINT>(width * kScale),
                                  static_cast<UINT>(height * kScale),
                                  GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bitmap);
  if (FAILED(hr)) return hr;
  D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
  props.dpiX = props.dpiY = 96 * kScale;
  if (FAILED(hr = d2d_->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt))) return hr;
  rt->BeginDraw();
  rt->Clear(Color(dark ? brand::dark_border_strong : brand::light_border_strong));
  for (int i = 0; i < static_cast<int>(cells.size()); ++i) {
    const Size size = cells[i].size;
    rt->SetTransform(D2D1::Matrix3x2F::Translation(kGap + (i % columns) * (cell.width + kGap),
                                                   kGap + (i / columns) * (cell.height + kGap)));
    rt->PushAxisAlignedClip({0, 0, size.width, size.height}, D2D1_ANTIALIAS_MODE_ALIASED);
    Canvas canvas(*this, rt.Get(), dark);
    cells[i].paint(canvas);
    rt->PopAxisAlignedClip();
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

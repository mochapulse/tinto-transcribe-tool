// The panel's drawing calls on Direct2D and DirectWrite, with colors from the palette. This is the
// only file pair that draws; the layout in panel/ is shared with other platforms.
#pragma once

#include <windows.h>

#include <objbase.h>

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <functional>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "panel/canvas.hpp"

namespace tinto::tray {

bool SystemUsesDark();
bool HighContrast();
COLORREF ToneColor(Tone tone, bool dark);  // from the palette; system colors in high contrast
std::wstring Widen(const std::string& text);
std::string Narrow(const std::wstring& text);

class Surface {
 public:
  using Paint = std::function<void(ICanvas&)>;

  // Needs COM. `mark` is the brand icon drawn by the panel; the surface does not own it.
  bool Init(HICON mark);
  // Runs `paint` with a canvas that measures text and draws nothing.
  void Measure(const Paint& paint);
  // Draws into the window at `dpi`. False when the device was lost and it must be painted again.
  bool Draw(HWND window, float dpi, bool dark, const Paint& paint);
  void Resize(UINT width, UINT height);

  struct Cell {
    Size size;
    Paint paint;
  };
  // Writes the screens to a PNG at 125% scaling, `columns` per row.
  HRESULT RenderSheet(const std::wstring& path, const std::vector<Cell>& cells, int columns,
                      bool dark);

 private:
  class Canvas;
  IDWriteTextFormat* Font(const TextStyle& style, bool glyph);

  HICON mark_ = nullptr;
  Microsoft::WRL::ComPtr<ID2D1Factory> d2d_;
  Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
  Microsoft::WRL::ComPtr<IWICImagingFactory> wic_;
  Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> target_;
  std::map<std::tuple<int, bool, int, bool, bool>, Microsoft::WRL::ComPtr<IDWriteTextFormat>> fonts_;
};

}  // namespace tinto::tray

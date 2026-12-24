// The Quick capture panel (draft B of tools/ui-spike): a drawing of a PanelModel with Direct2D.
// Layout is in DIPs. No window, tinto or process code here.
#pragma once

#include <windows.h>

#include <objbase.h>

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <array>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "tinto/app/job_view.hpp"

namespace tinto::tray {

enum class Theme { System, Light, Dark };
const wchar_t* ToString(Theme theme);

enum class Button { Theme, Capture, More, Folder };

struct PanelModel {
  Theme theme = Theme::System;  // the label of the theme button
  client::Phase phase = client::Phase::kNoJobs;
  std::wstring clock = L"00:00:00";
  std::wstring subtitle;
  std::array<client::StageBar, 3> stages{};
  std::vector<client::Column> microphone;  // waveform columns, newest last
  std::vector<client::Column> system;
  bool has_job = false;
  std::wstring message;  // an error or a failed stage's text; empty hides the line
};

struct Hit {
  Button button;
  D2D1_RECT_F box;
  float radius;
  std::wstring name;  // accessible name
  bool enabled;
};

bool SystemUsesDark();
bool HighContrast();
std::wstring PhaseName(client::Phase phase);

// Columns of the waveform and the samples each one covers (3 seconds across).
inline constexpr std::size_t kWaveColumns = 100;
inline constexpr std::size_t kWaveBucket = 480;

D2D1_SIZE_F PanelSize(const PanelModel& model);
std::vector<Hit> PanelHits(const PanelModel& model);  // in keyboard order

class Painter {
 public:
  // Needs COM. `mark` is the icon drawn in the header; the painter does not own it.
  bool Init(HICON mark);
  // `hover` and `focus` index PanelHits(model); -1 for none.
  void Draw(ID2D1RenderTarget* target, const PanelModel& model, bool dark, int hover, int focus);
  // Writes the models side by side to a PNG at 150% scaling.
  HRESULT RenderSheet(const std::wstring& path, const std::vector<PanelModel>& models, bool dark);
  ID2D1Factory* d2d() const { return d2d_.Get(); }

 private:
  struct Canvas;
  IDWriteTextFormat* Font(int size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                          bool glyph, bool wrap);

  HICON mark_ = nullptr;
  Microsoft::WRL::ComPtr<ID2D1Factory> d2d_;
  Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
  Microsoft::WRL::ComPtr<IWICImagingFactory> wic_;
  std::map<std::tuple<int, int, int, bool, bool>, Microsoft::WRL::ComPtr<IDWriteTextFormat>> fonts_;
};

}  // namespace tinto::tray

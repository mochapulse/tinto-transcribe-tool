# tinto desktop assets

The supplied brand kit defines the espresso cup with an amber band. The cup body is crema on dark
backgrounds and espresso on light ones; the band is always amber.
The original archive stays local. Edit the SVG sources and CSS here.

| File | Use |
| --- | --- |
| `svg/tinto-icon.svg` | Primary app icon on either background |
| `svg/tinto-mark-light.svg`, `svg/tinto-mark-dark.svg` | Transparent marks named for the background |
| `svg/tinto-tray.svg` | Small optical variant with a heavier handle and wider gaps |
| `svg/tinto-tray-on-dark.svg`, `svg/tinto-tray-on-light.svg` | Notification area marks without a background, named for the taskbar |
| `windows/tinto-tray-on-dark.ico`, `windows/tinto-tray-on-light.ico` | Notification area, picked by the taskbar theme |
| `windows/tinto.ico` | Windows executable and Start menu, 16/20/24/32/40/48/64/128/256 px |
| `linux/tinto.png` | 256 px Linux notification icon |
| `palette/tinto-palette.css` | System preference or explicit `data-theme="light"` / `data-theme="dark"` |

Run `bash src/branding/export.sh` from the repository root with Inkscape and ImageMagick 6.
The first three ICO frames use the small variant. Ship the exported files directly.
No graphics tools are needed at runtime.

Use lowercase **tinto** in a bold system sans serif. Use espresso text on amber
(5.49:1) and on the brighter hover fill (8.14:1). The darker light-theme link
color measures 5.97:1 on paper. Amber `#D97706` gives 2.95:1 on paper `#F7F6F3` and 2.80:1 on `#F5F0E6`, below the 3:1 needed by
graphics that carry information: on the light theme, status dots and other small indicators use
accent text `#9A4608` (5.97:1 and 5.68:1). Amber stays in the mark and in button fills with espresso
text. Use a solid, offset focus outline.

Failed stages and destructive actions use `--error` (`#B42318` light, `#F97066` dark), with
`--on-error` for text on an error fill (6.57:1 and 6.28:1). A failed stage also has its own shape, so
colour is never the only signal. Keep native
menus and notifications under OS theme control.

Open [review.html](review.html) locally. A shows a tray flyout and
[B](review.html#library) opens a completed job. The views share simulated state.
Stop recording to preview transcription completion followed by diarization.
The samples below the views show the tray SVG at 16, 20 and 24 CSS pixels.
No microphone, job files, model or network access is required.

## Win32 resources

The Windows tray ([ui/tray](../../ui/tray/README.md)) enables RC and compiles
`windows/tinto.rc`. It adds this kit's `windows/` directory to its
private include paths so both RC and C++ can resolve the resources.
Include `resource.h` and load `MAKEINTRESOURCEW(IDI_TINTO)` from the executable.

The export script also generates `windows/palette.hpp` for C++17 and `palette/tinto-palette.json`
from every token of the CSS, and fails if one cannot be exported or if the two dark blocks differ.
Keep one declaration per line. The header exposes values such as `tinto::branding::dark_accent` as
Win32 `COLORREF`; a translucent color adds a `_alpha` constant, and `light_has_icon_border` is false
where the CSS border is transparent.

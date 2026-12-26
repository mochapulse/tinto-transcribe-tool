---
name: tinto-win32-ui
description: "Trigger: write, change or review tinto's Windows UI: tray icon, Quick capture flyout, Win32, Direct2D, DirectWrite, DPI, theme or accessibility code. Skip CLI, core and Linux work."
---

# tinto Win32 UI

Native C++ only: Win32, Direct2D, DirectWrite and DWM. No UI framework, web view or script engine.

## Look things up

Check signatures, flags and behavior with the `microsoft-learn` MCP server (`.mcp.json`) before
relying on memory. Say which calls you could not verify.

## Rules

- **Logic.** The UI reaches tinto only through `tinto serve`. No `core/` headers, and no process or
  RPC work on the window message loop.
- **Tray.** `Shell_NotifyIconW` with `NOTIFYICON_VERSION_4`; re-add the icon on `TaskbarCreated`;
  left click and keyboard selection open the flyout; right click opens the tinto menu, drawn in
  the same window.
- **Flyout.** Borderless tool window placed with `CalculatePopupWindowPosition`; closes on Esc and
  when it loses activation; DWM rounded corners.
- **DPI.** Per-monitor v2. Lay out in DIPs and handle `WM_DPICHANGED`.
- **Theme.** Follow the system theme live (`WM_SETTINGCHANGE`, `ImmersiveColorSet`); the user can
  override it with System, Light or Dark. High contrast uses system colors.
- **Colors.** Only tokens from `src/branding/windows/palette.hpp`. It is generated: edit the CSS
  and run `src/branding/export.sh`.
- **Resources.** RAII for COM and GDI handles. Recreate device resources on `D2DERR_RECREATE_TARGET`.
- **Idle cost.** Paint only when invalidated. No timers or animation loops while hidden.
- **Accessibility.** Every control works with the keyboard, shows focus and, before release, is
  exposed through UI Automation.

## Verify

Build with MSVC on Windows, then ask the user to try it (human in the loop). Never claim a visual
result you have not seen.

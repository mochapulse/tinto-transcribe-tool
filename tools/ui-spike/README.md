# UI spike

Throwaway prototype of the Quick capture flyout in Win32, Direct2D and DirectWrite. It has no
tinto logic and is never installed or shipped. Plan: T6 in
[the 0.3.4 plan](../../odd/release/scope/2026-12-21_22-30_v034-desktop-integration.md).

## Build

From WSL, with Visual Studio Build Tools installed on Windows:

```bash
bash tools/ui-spike/build.sh
```

The executable lands in `%USERPROFILE%\Downloads\tinto-ui-spike\tinto-ui-drafts.exe`.

## Drafts

The flyout holds three styles over simulated data; `A`, `B` and `C` switch between them. A is the
review.html layout, B is compact like Windows quick settings, C has a branded espresso header.
Stop recording to watch transcription and diarization advance. No microphone or job files are
touched.

To write both themes to PNG, run it from WSL inside a Windows folder:

```bash
tinto-ui-drafts.exe --render .
```

## Human check

1. Run the executable. A tinto icon appears in the notification area or its overflow.
2. Right click it: the flyout opens next to the icon. Left click does the same.
3. Press Esc, and also click outside: the flyout closes.
4. Change the Windows theme with the flyout open again: colors follow it.
5. The theme button cycles System, Light and Dark.
6. Tab and Enter work without the mouse.
7. Text is sharp at your display scale, and on a second monitor with another scale.
8. Restart Explorer: the icon returns.
9. `⋯` then "Quit tinto tray" removes the icon and ends the process.

The theme choice is not saved between runs.

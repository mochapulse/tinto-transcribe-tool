# tinto tray (Windows)

`tinto-tray.exe` puts tinto in the notification area and opens the Quick capture panel. It ships
in the Windows ZIP next to `tinto.exe`; `install.ps1` adds it to the Start menu as **tinto**.

## Use

- The icon starts from the Start menu, and also whenever `tinto record` starts a recording and no
  tray is running in the session. If it cannot start, recording goes on as usual.
- Right click, left click or the keyboard open the panel. Esc or a click elsewhere closes it.
- The round button starts or stops recording. It is disabled while a job is being transcribed or
  diarized; **Start recording** in the menu still records a new job then.
- The panel shows the recording job, else the job being processed, else the newest one: elapsed
  time (or the length of the recorded speech), state and name, the live signal (microphone in
  amber, system audio in gray) and the three stages.
- The **⋯** button (or the Menu key, or Shift+F10) has Start/Stop, Rename job, Open job folder,
  Delete job (to the trash, restorable for 15 days with `tinto restore`) and Quit tinto tray.
- It shows a Windows notification when a job completes or a stage fails. It learns this by polling
  (every 5 seconds, every second while the panel is open), so what happened while it was closed is
  not announced, nor is a stage that is run again and ends between two polls. Windows may hold
  notifications back (Do not disturb, or turned off in Settings); the job is unaffected.
- The theme button cycles System, Light and Dark. The choice is kept in `~/.tinto/tray.ini`.

Only the tray in the default install folder (`%LOCALAPPDATA%\Programs\tinto`) registers the icon
GUID; other copies identify the icon by window and ID.

Quit removes the icon and ends the tray's `tinto serve` children. Recording and processing keep
running. The tray and the command line see the same jobs only when they use the same
`TINTO_HOME`.

## Design

The tray links neither the core, whisper nor sherpa.

| Part | File |
| --- | --- |
| Window, icon, menu, dialogs, live signal | `main.cpp` |
| Two `tinto serve` children (poll, commands) on their own threads | `backend.cpp` |
| Drawing of the panel (Direct2D, DirectWrite) | `panel.cpp` |
| UI Automation for the drawn controls | `accessibility.cpp` |
| Protocol client, job state mapping, alerts, waveform columns | `app/include/tinto/app/` (`client.hpp`, `job_view.hpp`, `alerts.hpp`) |

See [docs/serve-protocol.md](../../docs/serve-protocol.md) and
[docs/live-signal.md](../../docs/live-signal.md).

## Check

```text
tinto-tray.exe --render <directory>    # panel-light.png and panel-dark.png with sample states
tinto-tray.exe --check-resources       # exit code 0 when the embedded icons load
```

`ctest` covers the protocol client and state mapping (`tray-client`, all platforms), the
alert rules (`alerts`), the
auto-start rules (`companion-hook`) and the tray's pipes and threads against `tinto-fake`
(`tray-backend`, Windows). The window itself is checked by hand on Windows 11.

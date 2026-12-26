# tinto tray (Windows)

`tinto-tray.exe` puts tinto in the notification area. It is tinto's graphical interface on Windows
and offers what the CLI does; no separate desktop window is planned for Windows. It ships in the Windows ZIP next to
`tinto.exe`; `install.ps1` adds it to the Start menu as **tinto**.

## Use

- The icon starts from the Start menu, and also whenever `tinto record` starts a recording and no
  tray is running in the session. If it cannot start, recording goes on as usual.
- A left click or keyboard selection opens the panel; a right click opens the tinto menu. Both
  close with Esc or a click elsewhere. In the panel, the Menu key or Shift+F10 opens the menu.
- The panel has six tabs: **Capture**, **Jobs**, **Trash**, **Setup**, **Health** and **Help**.
  It has a fixed size of 360 by 600 DIPs, follows the monitor's scaling and shrinks when the panel
  would not fit the screen, as at high scaling on a small one.
- An error appears at the bottom. A long one is shortened so that it covers no button; press it to
  read all of it, and press it again to shorten it.
- **Capture** has the record button, the elapsed time (or the length of the recorded speech), the
  state and name of the job, the live signal (microphone in amber, system audio in gray), the three
  stages, the recording options and the three newest jobs. The round button is disabled while a job
  is being transcribed or diarized; **Start recording** in the menu still records a new job then. The
  job above the options is the recording one, else the one being processed, else the newest one.
- **Recording options** (also in the menu): the source (**Both**, **Microphone** or **System**),
  the input device, and whether transcription and speaker labels start on their own. They apply to
  the next recording, from the panel or the menu, and are not kept after the tray quits. **Both**
  with the default microphone records whatever sources are available.
- There is no name field before recording. Double-click the name, press F2 or use the pencil to
  edit it in place, also while it records: Enter or a click elsewhere saves, Esc cancels, and a
  blank name keeps the previous one. A job without a name shows its ID.
- **Jobs** lists every job, newest first, with its length and the state of its stages. Scroll with
  the mouse wheel, the arrow keys, Page Up, Page Down, Home, End or the two arrow buttons, which
  also serve assistive technology.
- A job's card (or **Current job** in the menu) opens its view: rename, open the folder, copy the
  ID, and one card per stage with **Start**, **Stop**, **Resume** or **Run again**. Transcription
  takes a model, a language and a thread count; speaker labels take a speaker count and a thread
  count. **Auto** leaves the choice to tinto. The options apply to the next start and are not kept
  after the tray quits. A failed stage shows a cross.
- **Align** merges speaker labels into the transcript, from the latest runs or the chosen ones.
  **Open transcript** opens the newest Markdown transcript, aligned or not, in the application for
  `.md` files, else in Notepad.
- **Delete** offers the whole job, only the transcripts or only the audio, and asks first. All go to
  the trash for 15 days; not while a stage of the job runs.
- **Trash** lists what was deleted, newest first, with what it holds (the whole job, the transcripts
  or the audio) and the days it has left. **Restore** brings back exactly that entry. When it cannot,
  for example because newer files are in place or the job itself is still deleted, the reason is
  shown and the entry stays. A long list scrolls like the job list.
- **Setup** shows this computer and the picked models. **Calibrate** is `tinto calibrate` and **Run
  setup** is `tinto init`, with the options above them; turning on **lazy** turns off **verify**, and
  the reverse. They can download models. One that ends with a problem (for example a model that could
  not be downloaded) says "finished with problems" and why. While one runs, the tab shows its latest progress lines and
  no other can be started. A calibration clip of your own is chosen in the Windows file dialog.
- **Install CUDA add-on (GPU)** first reports whether this computer can use it. When it can, a
  confirmation names the download size; nothing is downloaded before **Download**.
- **Health** is `tinto health`, read again each time Setup or Health is opened. **Run doctor** is
  `tinto doctor`: it verifies the checksums and lists the files, the engines and the data folder.
- **Help** lists what tinto does, its version, **Update tinto** and **Quit tinto tray**, which the
  menu has too.
- **Update tinto** asks first, then closes the tray and opens a console window that runs
  `tinto update` once the tray is gone (the installer replaces nothing while it runs). The window
  shows the result and stays until Enter is pressed; the tray is opened again, updated or not. The
  button is disabled while anything records, is processed or is being set up, so an update never
  touches a recording; the installer also refuses while any other tinto process runs.
- It shows a Windows notification when a job completes or a stage fails. It learns this by polling
  (every 5 seconds, every second while the panel is open), so what happened while it was closed is
  not announced, nor is a stage that is run again and ends between two polls. Windows may hold
  notifications back (Do not disturb, or turned off in Settings); the job is unaffected.
- The theme list at the top (or **Theme** in the menu) picks System, Light or Dark. The choice is
  kept in `~/.tinto/tray.ini`.

## Keyboard and screen readers

| Key | Does |
| --- | --- |
| Tab, Shift+Tab, arrow keys | Move between the controls of the panel, the menu, a list or a dialog |
| Enter, Space | Press the focused control |
| Esc | Close the dialog or list, else the panel |
| Up, Down on the first or last shown row; Page Up, Page Down, Home, End | Scroll the job or trash list |
| F2 | Edit the name (Capture and the job view) |
| Menu key, Shift+F10 | Open the tinto menu |

A button that its own action disables, such as **Run doctor** or **Calibrate**, keeps the focus
and ignores presses until it is enabled again.

The panel is drawn by the tray, so it describes itself through UI Automation: a text item with the
state, the stages, the texts of the screen and the whole error message, then every control with its
name, state (selected, on or off) and whether it is enabled. Controls can be invoked and focused
from there. A screen reader is not told by itself when a poll brings a new error or new progress of
a setup; it reads them when you move to the text item.

Only the tray in the default install folder (`%LOCALAPPDATA%\Programs\tinto`) registers the icon
GUID; other copies identify the icon by window and ID.

Quit removes the icon and ends the tray's `tinto serve` children. Recording and processing keep
running. A setup, calibration, CUDA download or doctor started from the tray is stopped at once,
with the downloads it started. The tray and the command line see the same jobs only when they use the same
`TINTO_HOME`.

## Design

The tray links neither the core, whisper nor sherpa.

| Part | File |
| --- | --- |
| Window, icon, input, what each control does, live signal | `main.cpp` |
| `tinto serve` children on their own threads: poll, job commands, record and stop, setup, health. So a slow call never delays stopping a recording | `backend.cpp` |
| The window that runs `tinto update` and reopens the tray | `update.cpp` |
| Drawing calls on Direct2D and DirectWrite, palette colors | `canvas_d2d.cpp` |
| UI Automation for the drawn controls | `accessibility.cpp` |
| `--render` sample states | `render.cpp` |
| Drawing-call interface, shared with other platforms | `panel/canvas.hpp` |
| Shown state, controls and their actions | `panel/model.hpp` |
| Button, toggle, drop-down, dialog, bars and dots | `panel/widgets.cpp` |
| Header, tab bar, error banner, scaling, recording request | `panel/panel.cpp` |
| One file per tab, and the right-click menu | `panel/tab_*.cpp`, `panel/menu.cpp` |
| Stage options, run and delete choices | `panel/choices.cpp` |
| Protocol client, job state mapping, alerts, waveform columns | `app/include/tinto/app/` (`client.hpp`, `job_view.hpp`, `alerts.hpp`) |

Nothing in `panel/` includes a platform header. A screen is drawn through `ICanvas` and returns its
controls as data (`Action` and argument); the window performs them. Hit testing, keyboard order and
UI Automation read the same list.

See [docs/serve-protocol.md](../../docs/serve-protocol.md) and
[docs/live-signal.md](../../docs/live-signal.md).

## Check

```text
tinto-tray.exe --render <directory>    # panel-light.png and panel-dark.png with every screen
tinto-tray.exe --check-resources       # exit code 0 when the embedded icons load
```

`ctest` covers the protocol client and state mapping (`tray-client`, all platforms), the
alert rules (`alerts`), the
auto-start rules (`companion-hook`), the panel layout (`tray-panel`) and the tray's pipes, threads and update window (with stubs,
never a real update) against `tinto-fake` (`tray-backend`; both on Windows). The window itself is checked by hand on Windows 11.

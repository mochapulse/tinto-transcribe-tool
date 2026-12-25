# 2026-12-21_22:30 — tinto 0.3.4 to 0.3.7 desktop integration

Plan revision: 10

Implementation authorization: revision 7 authorizes T6 step 1 only (user request of 2026-12-24:
"Hagamos una prueba pequeña"). T1 to T4 are pending.

## Revision 7 — release split and native UI

Decided by the user on 2026-12-24. This section overrides older text below where they differ.

### Releases

Each release is tested on its own, including the upgrade from the previous one.

| Release | Content | How it is tested |
| --- | --- | --- |
| 0.3.4 | Automatic processing (merged), T3 job names | CLI on Windows and Linux |
| 0.3.5 | T4 delete with trash | CLI, with backdated trash entries |
| 0.3.6 | T1 Windows tray and Quick capture, T5 branding | Windows 11, by hand |
| 0.3.7 | Notifications on Windows and Linux (T2) | Windows 11 and a real Linux desktop |

The Job Library (design B) moves to the later native desktop UI.

### T4 changes: trash

- `tinto delete` moves data to `~/.tinto/trash/`, for a whole job, its audio or its transcripts.
- Each entry records when it was deleted. Every CLI command compares that time with now and purges
  entries older than 15 days. Nothing is purged if no command runs.
- `tinto restore <id>` brings an entry back. Proposed by Claude; the user has not objected.

### Notification changes

Notify when a job completes and when a stage fails, on Windows and Linux.

### Windows UI stack

Hand-written Win32, Direct2D, DirectWrite and DWM, compiled natively. No UI framework, web view or
script engine: the priority is low resource use with full control of the design. Working rules are
in [the tinto-win32-ui skill](../../../.agents/skills/tinto-win32-ui/SKILL.md).

The cost is accepted: hover, focus, animation, DPI and UI Automation are written by hand.

### Quick capture design ideas

Starting point: design A in [review.html](../../../src/branding/review.html). It is not approved;
T6 step 3 picks the style.

- Opens on right click of the tray icon; left click and keyboard selection do the same.
- About 385 DIP wide, rounded, 22 DIP padding.
- Header with the tinto mark and a state pill (Recording, Transcribing, Diarizing, Ready).
- Large tabular-figure clock, with job name and date below.
- Waveform in the accent color.
- Full-width primary button: Start or Stop recording, disabled while the job finishes.
- One row per stage with its state or percent.
- Footer with "Open job folder"; a `⋯` button holds "Open folder" and "Quit".
- Rename and job status, from the T1 menu, live in the panel.
- Follows the system light or dark theme; a button cycles System, Light and Dark, and is remembered.
- "All jobs" from the mock is dropped until the Job Library exists.

### T6 — Native UI spike

Code in [tools/ui-spike](../../../tools/ui-spike/README.md), standalone and never shipped.

- [x] Step 1: minimal tray icon and flyout that builds with MSVC on Windows.
- [x] Step 2 (human in the loop): the user ran it on Windows and sent a screenshot of the flyout
  open in dark theme at 100% scale (2026-12-24). The other checklist items were not reported.
- [x] Step 3 (the user picked draft B on 2026-12-24): two or three compiled drafts of Quick capture with simulated data, in light and dark.
  The user picks a style before any product code. Starts after step 2 passes.

Evidence, step 1 (2026-12-24): MSVC 19.51 built it with `/W4` and no source warnings; 498 KB
executable with a static runtime; it stayed alive for 3 seconds with a 1.8 MB private set and an
11.6 MB working set, flyout not yet opened. Nothing visual has been verified.

Evidence, step 3 (2026-12-24): three drafts built with `/W4` and no source warnings, and rendered
to PNG in light and dark. Live behavior of the drafts awaits the user. The focus ring now shows only
after keyboard use.

## Scope and order

Windows gets a native notification-area process as the first milestone. Linux gets local
desktop notifications. Define the app identity and palette now so the Windows icon and
Linux notifications can share the same identity and a later UI can use the same colors.

The stable release stays at 0.3.3 while these tasks are being implemented. Publish 0.3.4
from main after the agreed desktop scope and the automatic recording workflow pass their
release checks. The [automatic processing change](2026-12-21_22-11_v034-plan.md) supplies
the job lifecycle this desktop work will use.

## T1 — Windows notification-area process

Ship a native Win32 companion in the Windows package. Use a hidden top-level window and a
stable icon GUID for `Shell_NotifyIconW`, and show a native context menu. Re-add the icon
after `TaskbarCreated`, restore focus after the menu closes, and remove the icon when the
companion exits. Use one companion per Windows session. Install a per-user Start menu
shortcut so the user can run it explicitly.

When a Windows user starts a recording through any valid `tinto record` option
combination, also start the companion if it is not already running in that session.
This includes foreground and background capture, with or without `--process`, and
JSON output. Start it once the job is accepted and before a foreground recording
blocks. The companion discovers the active job from the shared job state, so a CLI
recording appears in its menu without creating a second job. Reuse the existing
session instance when present. If the desktop or companion is unavailable, recording
continues and JSON output remains valid. A failed or invalid record request must not
start the companion. Closing the companion leaves recording and other workers running.
An explicit later `tinto record` may start it again.

Initial menu:

- **Start recording** — Create a normal tinto job with automatic processing enabled.
- **Stop recording** — Close capture on the active job and let transcription and
  diarization finish according to the recorded job state.
- **Job status** — Show capture, transcription and diarization state for the selected job.
- **Rename job** — Set or change the selected job's display name.
- **Open job folder** — Open the selected job directory in Explorer.
- **Quit tinto tray** — Close the icon and its protocol child. Detached job workers keep running.

Use the bundled, matching `tinto serve` child over stdin/stdout JSON-RPC with the existing
version handshake. Send `record` with `process: true`, use `jobs` and `status` for state, and
send `stop` for capture. Keep RPC communication off the window message loop. Starting,
stopping, and opening a job must reuse the CLI's IDs and state. The companion and its
shortcut must be covered by the existing Windows installer and active-process guard.

For completion alerts in the tray prototype, test the Shell's existing `NIF_INFO`
notification support. The Windows App SDK's `AppNotificationManager` is a separate native
option for persistent or actionable Windows notifications, with extra deployment work.
Cloud delivery is outside this release.

Acceptance on native Windows 11: launch the icon from the installed shortcut, start and
stop a recording from its menu, observe the same job from the CLI, and verify the generated
result. Exercise repeated launches, a recording started from the terminal, tray exit
during work, Explorer restart, keyboard interaction, and install/upgrade/uninstall in a
prefix with spaces and non-ASCII characters.

Also exercise CLI recordings in foreground and background, with `--process` and
`--json`, and confirm that the icon shows the same active job without duplicate
companions. Verify invalid requests, a missing companion, and exiting the tray during
capture. Confirm recording remains usable and JSON remains parseable in each case.

References: [Windows notification area](https://learn.microsoft.com/en-us/windows/win32/shell/notification-area),
[taskbar recreation](https://learn.microsoft.com/en-us/windows/win32/shell/taskbar),
[native popup menus](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-trackpopupmenu),
[Windows notification API options](https://learn.microsoft.com/en-us/windows/apps/develop/notifications/),
and [tinto's serve protocol](../../../docs/serve-protocol.md).

## T2 — Linux desktop notifications

Send local notifications to `org.freedesktop.Notifications.Notify` on the user's
D-Bus session. Compare the low-level `libdbus-1` client with `sd-bus` for optional
deployment on Debian and Arch. The result should work against the desktop's own
notification server and require no tray or window-manager-specific integration.
A missing session bus, absent notification server, disabled notifications, or timeout
must leave the job result intact. Record delivery errors as diagnostics. Use a bounded
IPC call and keep the payload generic, with no transcript content.

Proposed first event: notify once when an opted-in automatic job has completed
diarization. Test successful delivery, repeated worker reporting, and a missing notification
service without opening capture devices in CI. Confirm visible delivery on real Linux
desktop sessions, including one non-GNOME notification daemon or compositor
configuration. The development WSL session has a bus but no
`org.freedesktop.Notifications` service, so it can verify only the unavailable-service behavior.

Reference: [freedesktop D-Bus notification protocol](https://specifications.freedesktop.org/notification/latest/protocol.html).

## T3 — Job names

Allow an optional display name at creation with `tinto record --name "Project meeting"`
and allow renaming existing jobs with `tinto rename <id> --name "New name"`.
Expose the same operations through `tinto serve` and the Windows companion. Display
the name alongside the ID in job lists and status. Unnamed jobs keep their existing
timestamp and ID presentation. Names are plain text, support Unicode, and are never
used as paths or identifiers. Reject empty or whitespace-only names and control
characters, and impose a documented length limit.

Persist the optional name in job metadata, treating its absence as unnamed so older
jobs remain readable. Set it before recording starts, including foreground recording.
Use the existing locked job update for renames so concurrent stage checkpoints do
not overwrite the name or lose progress. Renaming preserves the job ID, timestamps,
audio, transcripts, stage state and directory. Propagate the field through typed app
results and JSON serialization, and keep CLI and UI on the same app use case.

Verify named and unnamed creation, Unicode names, validation errors, renaming old
jobs and jobs with active stages, concurrent checkpoint updates, CLI and JSON-RPC
parity, persistence after restart, and unchanged audio and stage artifacts. Exercise
the Windows menu against the same job visible in the CLI.

## T4 — Delete jobs and artifacts

Add these commands to the shared app API and CLI, and expose the same use cases through
`tinto serve` for the Windows companion:

- `tinto delete <id>` removes the entire job directory, including metadata, audio,
  transcripts, diarization results and checkpoints.
- `tinto delete <id> transcript` removes all transcription runs and transcript-bearing
  alignment outputs while preserving the WAV, job metadata and diarization results.
  Clear the transcription stage state and checkpoints so it can be started again.
- `tinto delete <id> audio` removes the recorded WAV while retaining transcripts,
  metadata and other job artifacts. Mark audio as unavailable, and report a clear
  error when an operation needs it. Do not report a removed recording as playable.

Keep IDs and timestamps unchanged for partial deletion. Prevent deletion while a
worker for the job is active, with a clear error, and coordinate the worker check
and deletion with job and stage locks to avoid races with new workers. Do not follow
symlinks or junctions outside the job directory. Report missing jobs and filesystem
errors accurately. The listed commands work in noninteractive use. JSON output must
remain machine-readable.

Test each command on jobs with multiple transcript and alignment runs, on older jobs,
and while each stage is active. Verify preserved artifacts byte-for-byte, restart and
status behavior, missing audio errors, concurrent launches, paths with spaces and
Unicode, link boundaries, and CLI and JSON-RPC parity on Windows and Linux.

## T5 — Branding and palette

The [development kit](../../../src/branding/README.md) uses the supplied espresso,
amber and crema identity. It replaces the provisional burgundy palette.
The Windows ICO includes a small cup variant for 16, 20 and 24 px. Use the
256 px PNG for Linux notifications. Keep OS menus and notifications native.

The [interactive review](../../../src/branding/review.html) compares a compact capture
flyout and a job library. Both are design options pending review. The mock data,
waveforms and custom panels do not change T1 or the protocol. Check the installed
icon on real taskbars at different scaling factors before release.

### Windows icon and color plan

1. Embed [tinto.rc](../../../src/branding/windows/tinto.rc) in the Windows
   companion. Use the executable's first icon for its Start shortcut and
   `IDI_TINTO` for the notification area. Load the small system metric with
   [LoadIconMetric](https://learn.microsoft.com/en-us/windows/win32/api/commctrl/nf-commctrl-loadiconmetric)
   and pass the handle to `Shell_NotifyIconW` with `NIF_ICON`. Restore the same
   branded icon after Explorer restarts. Release owned handles on replacement or exit.
2. Keep the espresso tile (#1C1917), crema cup (#F5F0E6) and amber band (#D97706)
   across themes. Expose job state in the tooltip and menu text. Leave taskbar
   background, native menu colors and system alerts under Windows control.
3. If a custom panel is approved, use the matching light or dark tokens from
   [palette.hpp](../../../src/branding/windows/palette.hpp). Honor theme changes
   and use system colors in high contrast. Keep the native menu usable by keyboard.
4. In Windows CPU CI, check the embedded icon group and shortcut target.
   On Windows 11, inspect the icon at 100%, 125%, 150% and 200% scaling in
   both themes and a contrast theme. Check the overflow area too.

A standalone Windows SDK and MSVC smoke test compiled the resource and C++17
palette from a path with spaces and loaded all nine sizes from the test executable.
Verification in the installed companion remains pending.

Reference: [WCAG 2.2 minimum text contrast](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum.html).

## Release checklist

- [ ] Verify the installed native Windows tray and its complete automatic job flow.
- [ ] Verify local Linux notifications and non-blocking behavior without a desktop service.
- [ ] Approve the icon and color tokens, and apply the icon in the packaged integrations.
- [ ] Upgrade from 0.3.3 with the three stage controls, profiles, jobs and models preserved.
- [x] Pass the Windows and Linux CPU package workflows. Verify the version-matched optional
  CUDA add-on separately before advertising it for 0.3.4.
- [x] Bump `VERSION` on the release branch, merge into main, create `v0.3.4` there, and
  verify the published assets. Until then, `v0.3.3` remains the stable release.

Style decision (2026-12-24): draft B, compact, with a waveform of the real audio signal.

## T7 — Live signal from the recorder (0.3.6)

Decided by the user on 2026-12-24: the recorder shares its own signal; the panel opens no audio
device.

- The record worker copies each captured block, per source (microphone and system), into a ring
  buffer in shared memory: 16 kHz mono float, a few seconds long. The copy happens in the capture
  callback, before the mixer and the speech gate, so silence is visible.
- The copy never blocks or allocates on the audio thread. One writer and one ring per source; a
  reader that is slow, gone or crashed cannot affect recording.
- A header carries the layout version, a running sample count and a last-write time, so a reader
  detects overwritten data and a dead writer.
- The mapping is named after the job ID, local to the user's session, and vanishes with its
  processes. No audio goes to disk, the network or `tinto serve`. Any process of the same user
  could read it, as it could open the microphone itself.
- OS code stays behind one core boundary. Windows first; other platforms publish nothing yet.
- The flyout reads about 30 times per second, only while visible, and draws each source in its own
  color (min and max per pixel column).

Acceptance:

- Unit tests for the ring: wrap-around, overwrite detection, concurrent writer and reader, dead
  writer. A recorder test with the fake capture shows both sources and leaves `audio.wav` and the
  time map byte-identical to the baseline.
- Recording works unchanged when the mapping cannot be created.
- On Windows 11 (human in the loop): the panel follows speech and system audio while
  `tinto record` runs, and goes flat when it stops.

## T5 change: tray icon without a background

Requested by the user on 2026-12-24: the dark tile looks odd on the taskbar. The notification area
uses a transparent cup, crema on a dark taskbar and espresso on a light one, swapped live. The
executable and Start menu keep the tiled icon. Prototyped in tools/ui-spike; the user checks it on
the real taskbar.

## Revision 9 — execution

Implementation authorization: approved for revision 9. The user on 2026-12-24: "Arranca con
subagentes el plan. Ve de manera automática lo más posible. Solo informa cuando haya un problema
grave, o hayas terminado por completo todas las funcionalidades para el final HITL".

Out of scope: version bumps, tags, releases, pushes and merges to `main`.

### Decisions taken for execution (orchestrator assumptions)

- T3: names are limited to 120 Unicode code points, must be valid UTF-8, not blank and free of
  control characters. The optional job field does not bump the job format version.
- T4: trash entries live under `~/.tinto/trash/`, one directory per deletion with its metadata.
  Whole and partial deletions are both restorable. Restore fails, changing nothing, if it would
  overwrite existing data. A deleted or restored job is never recreated empty by a late worker,
  and a queued worker whose job was deleted exits instead of creating a new job. Deleted audio
  makes later operations that need it fail with a clear error.
- T1: the tray is `tinto-tray.exe` under `ui/tray/`, includes only `tinto/app/` headers, drives
  tinto through a `tinto serve` child and links neither whisper nor sherpa. It reads the live
  signal through a small app header backed by a library without those dependencies.
- T1: `jobs` and `status` JSON gain the job name and an `auto_process` flag.
- T2: Linux uses sd-bus loaded at run time with `dlopen`, so no new hard dependency; Windows alerts
  come from the tray with `NIF_INFO`. One alert per job completion and per stage failure.

### Tasks, criteria and boundaries

Every task: Linux configure with `-DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF
-DTINTO_WITH_DIARIZATION=ON`, build without new warnings, full `ctest --output-on-failure
--timeout 300` passing (rerun a timing-only installer failure once and report it). Tests cover the
new behavior, and help text, README and `docs/serve-protocol.md` match it.

- [x] T3 — Job names, as in "T3 — Job names" above and the decisions. Depends on: none.
  Touches: core job model, app/, cli/, docs, existing tests.
- [x] T7 — Live signal, as in "T7" above. Also builds with MSVC on Windows and its ring tests pass
  there. Depends on: none. Touches: core capture pipeline and new signal files, app/include,
  CMakeLists, new tests.
- [x] T4 — Delete, trash, restore and 15-day purge run by every CLI command, over CLI and serve.
  "T4" above applies except that deletion moves to the trash. Depends on: T3.
  Touches: core store, app/, cli/, docs, tests.
- [x] T1 — Windows tray and Quick capture (draft B of tools/ui-spike), as in "T1", "Quick capture
  design ideas" and "T5 change" above: names, rename, delete via the menu, live signal per source,
  theme button remembered, auto-start from `tinto record`, packaged in the Windows ZIP with a Start
  menu shortcut from install.ps1. Builds with MSVC `/W4`; a render-to-PNG option shows the panel in
  light and dark. Depends on: T3, T4, T7. Touches: ui/tray/, app/, cli/record, CMakeLists, install/,
  CI packaging checks, docs, tests.
- [x] T2 — Alerts on completion and failure, on Windows and Linux. A missing bus or notification
  server leaves the job result intact, with a diagnostic. Depends on: T1.
  Touches: core/app worker completion, ui/tray, docs, tests.

Final human check: the user on Windows 11 (tray, panel, live signal, names, trash, alerts) and on a
Linux desktop (alerts).

### Execution

Plan branch: feat/desktop-integration (from main at 0c4a697).
- Wave 1: T3 and T7, in parallel; T3 does not edit CMakeLists.
- Wave 2: T4. Wave 3: T1. Wave 4: T2.
Workstations: ~/.cache/drbe-agents/tinto-transcribe-tool/<branch-slug>/.

#### Review log
| ID | Task | Round | Commit range | Verdict | Severity | Finding | Resolution |
|---|---|---|---|---|---|---|---|
| - | T3 | 1 | da2779a..bcbd2a4 | PASS | - | none; Windows not built | merged |
| - | T7 | 1 | da2779a..b89def9 | PASS | - | none; `install-layout` also fails at base on Windows with diarization ON | merged; fix in T1 packaging |
| R1 | T4 | 1 | 35a5402..2efff59 | PASS | minor | failed rollback drops the trash entry and its files | fixed in a0342cd; final review pending |
| R2 | T4 | 1 | 35a5402..2efff59 | PASS | minor | linked trash directory breaks restore and purge | fixed in a0342cd; final review pending |
| R3 | T1 | 1 | 1881241..3f1307f | FAIL | blocker | `tray.manifest` not committed (hidden by `*.manifest` in .gitignore); Windows cannot configure | fixed in 1ee1f7b, confirmed in round 2 |
| R4 | T1 | 1 | 1881241..3f1307f | FAIL | major | deleting a finished job's transcript shows it as transcribing forever | fixed in eb0d61f, confirmed in round 2 |
| R5 | T1 | 2 | 1881241..8981697 | FAIL | blocker | `install-ps1` expects the shortcut under the junction target | fixed in 50095fe, confirmed in round 3 |
| - | T1 | 3 | 8981697..8d4bee5 | PASS | - | bounded recheck of R5 | merged |
| R6 | T2 | 1 | 48c35a5..a78d45d | PASS | minor | on Linux a killed or crashed worker sends no alert | documented limit in README |
| R7 | all | final | 0c4a697..df45536 | PASS | minor | CHANGELOG omits most of the release | fixed in the release commit |

Open follow-up (inferred from the code, not tested): `install.ps1` reads the user PATH expanded and
writes it back, which may turn `%VAR%` entries into literal text. Running `test-install.ps1`
locally does that to the real user PATH.

## Where we stopped — 2026-12-24 (read this first)

All tasks passed review, including the final review of the whole plan. Releasing 0.3.4 (revision
10). Still open: visible alerts on Windows 11 and a Linux desktop (human check), and the CUDA
add-on for 0.3.4.

## Revision 10 — one release

The user on 2026-12-24: "Perfecto. Termina todo y saca 0.3.4", and on the scope question chose
everything in 0.3.4. This overrides the release split of revision 7: job names, delete and trash,
tray and Quick capture, branding and alerts ship together in 0.3.4. It also lifts the revision 9
exclusion of the version bump, tag, release, push and merge to `main`, for 0.3.4 only.
Order: T2, independent review, final review of the whole plan, CI, `VERSION` bump, merge, tag
`v0.3.4`, verify the published assets.


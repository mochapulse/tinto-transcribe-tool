# 2026-12-21_22:30 — tinto 0.3.4 desktop integration

Plan revision: 1

Implementation authorization: pending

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

Initial menu:

- **Start recording** — Create a normal tinto job with automatic processing enabled.
- **Stop recording** — Close capture on the active job and let transcription and
  diarization finish according to the recorded job state.
- **Job status** — Show capture, transcription and diarization state for the selected job.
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

## T3 — Branding and palette

Define the lowercase `tinto` wordmark and an icon mark that is recognizable in the
notification area. Produce a Windows `.ico` with small sizes and a matching Linux
notification icon. Preview the mark at 16, 20 and 24 pixels against light, dark and
high-contrast backgrounds. Leave native menus and notifications under system theme
control. Use the palette in branded assets and as design tokens for a later UI.

Candidate palette for review:

| Role | Light | Dark |
| --- | --- | --- |
| Background | `#FBF8F5` | `#161217` |
| Surface | `#FFFFFF` | `#211B22` |
| Main text | `#231B20` | `#F6EEF3` |
| Secondary text | `#625561` | `#BAA9B7` |
| Brand accent | `#8C2448` | `#F08AAF` |
| Text on accent | `#FFFFFF` | `#28111B` |
| Success | `#23664D` | `#84D7AC` |
| Error | `#A12630` | `#FFACAA` |

The sampled main text pairs measure 15.89:1 and 16.28:1. The accent button
text pairs measure 8.53:1 and 7.55:1. Review any additional rendered state with
its actual background. Pair color with an icon or text label for recording,
success and failure. Approval of the icon and palette is a design deliverable.

Reference: [WCAG 2.2 minimum text contrast](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum.html).

## Release checklist

- [ ] Verify the installed native Windows tray and its complete automatic job flow.
- [ ] Verify local Linux notifications and non-blocking behavior without a desktop service.
- [ ] Approve the icon and color tokens, and apply the icon in the packaged integrations.
- [ ] Upgrade from 0.3.3 with the three stage controls, profiles, jobs and models preserved.
- [ ] Pass the Windows and Linux CPU package workflows. Verify the version-matched optional
  CUDA add-on separately before advertising it for 0.3.4.
- [ ] Bump `VERSION` on the release branch, merge into main, create `v0.3.4` there, and
  verify the published assets. Until then, `v0.3.3` remains the stable release.

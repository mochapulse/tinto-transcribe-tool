# Tinto on Windows and CPU-only Arch

> **Historic document.** This page was written for v0.1.x and v0.2.0, which transcribed in real time
> (`record -m`, `-q`, `-l`, `-t`, live windows and a `diarize` command). Those modes and
> options were removed: tinto now records speech into a job and transcribes and diarizes later,
> at its own pace, as independent stages. For current commands see the [README](../README.md),
> the [CHANGELOG](../CHANGELOG.md) and the
> [plan revision](../plans/2026-12-19_staged-jobs-plan-revision.md). The platform facts below
> remain valid.

## Windows 11

- The benchmark machine was checked natively with `tinto -v` and `tinto health`; capture uses
  shared-mode WASAPI endpoints (loopback for system audio) and never takes ownership of a device.
- The packaged build uses CPU inference even on the tested RTX 3050 Laptop GPU. CUDA is an
  experiment, not a shipped feature.
- The installer puts the package under `%LOCALAPPDATA%\Programs\tinto` by default. Open a new
  PowerShell session if the command is not yet on the current session's PATH.

## CPU-only Arch Linux

- Run the installer as the desktop user. It detects Arch, installs missing runtime packages
  (it may invoke `sudo`), verifies the archive and writes a machine-specific profile. Do not copy
  the Windows profile to Arch. No compiler or GPU toolkit is required; provision `curl` first.
- Run capture in the logged-in user's audio session, not as root. Linux system capture reads the
  default sink monitor through PulseAudio or the PipeWire PulseAudio-compatible server. If no
  endpoints are reported on an Arch PipeWire desktop, check `pactl info` and the user services
  for [pipewire-pulse](https://archlinux.org/packages/extra/x86_64/pipewire-pulse/) and
  [WirePlumber](https://archlinux.org/packages/extra/x86_64/wireplumber/) before changing tinto
  settings.
- Model choice on a CPU-only machine comes from the shipped benchmark table and the speed probe
  (`tinto init`, `tinto calibrate`); see [bench-table.md](bench-table.md). Windows benchmark speeds
  do not establish throughput on the Arch PC.

## Where the data lives

Recordings, transcripts and speaker turns are stored per job under `~/.tinto/jobs/<id>/`
(`TINTO_HOME` overrides the data directory). The archived [benchmark reports](benchmarks/README.md)
include methods, source links, measurements and limits. No model weights, recordings or reference
transcripts are committed.

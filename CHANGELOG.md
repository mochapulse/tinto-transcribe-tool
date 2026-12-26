# Changelog

## 0.4.0

### Added

- The Windows tray now offers what the CLI does, in six tabs:
  - **Capture**: record with a chosen source and input device, with or without automatic
    transcription and speaker labels, and rename a job while it records.
  - **Jobs**: every job and its view, to start, stop, resume or run again each stage with model,
    language, thread and speaker options, align, open the transcript or folder, copy the ID and
    delete.
  - **Trash**: list what was deleted and restore it.
  - **Setup**: calibrate, set up, and install the CUDA add-on.
  - **Health**: health and doctor.
  - **Help**: the version, update and quit.
- The right-click menu is drawn in the tinto style, and the panel and menu work with the keyboard
  and are described to screen readers.
- `tinto serve` gained what a UI needs for this; see `docs/serve-protocol.md`.

### Fixed

- On Linux, `--device` with part of a name no longer records a sink monitor when an input matches.

## 0.3.9

### Added

- `tinto update`, `tinto upgrade` and `tinto -u` install the latest release.

## 0.3.8

### Changed

- A recording started without a name is called `Untitled_<n>`. Numbers are not reused.
- The Windows tray icons without a background no longer cut off the cup handle.

## 0.3.7

### Changed

- Speaker separation uses the full segmentation model (6 MB) without added noise. Run `tinto init`
  to get it; until then the previous model keeps working.
- `tinto jobs`, `tinto status` and the tray finish jobs whose recorder died. A recording with saved
  audio is transcribed and labelled, including jobs interrupted before this version.
- On Linux, a killed or crashed worker raises the failure alert when tinto next notices it.

### Fixed

- Automatic speaker separation of long recordings reads them in blocks of up to 20 minutes, so it
  uses far less memory. The speaker count of a long recording can differ from earlier versions.
- A very long speaking turn no longer aborts speaker separation.
- A sentence with no duration gets the speaker around it.
- A stop request no longer fails a recording that is waiting to update its job.
- Uninstalling through another spelling of the install folder removes the shortcut and PATH entry.
- Retry build dependency downloads on HTTP errors.

## 0.3.6

### Changed

- Label speakers per sentence in aligned transcripts. Transcribe a job again to get this.
- Count speakers automatically with much less over-splitting on long meetings, and detect speech in
  quiet recordings that speaker separation missed. Run diarization again to get this. Diarization
  takes longer, because more speech is processed.

### Fixed

- `install.ps1` keeps `%VAR%` entries and the value type of the user PATH.
- Retry the sherpa-onnx header download during builds.

## 0.3.5

### Changed

- The optional CUDA add-on no longer depends on the tinto version. tinto pins the `ggml-cuda`
  module published for 0.3.3 and downloads the CUDA runtime and cuBLAS libraries with their
  license notices from NVIDIA, verified by size and SHA-256. An add-on installed by 0.3.3 is used
  without downloading it again.
- The download size shown by `tinto init` includes the complete NVIDIA archives. Installing the
  add-on needs the system `tar` (with `xz` on Linux).

## 0.3.4

### Added

- Start transcription during capture with `tinto record --process`. Start diarization
  automatically when both recording and transcription complete.
- Name jobs with `tinto record --name` and `tinto rename`.
- Move jobs, transcripts or audio to the trash with `tinto delete` and bring them back with
  `tinto restore`. Deleted data is kept for 15 days; after that, the next tinto command removes it
  for good.
- Ship a Windows notification-area companion with a Quick capture panel: start and stop
  recording, see each source's live signal, rename and delete jobs, and open the job folder.
  `tinto record` starts it, and the installer adds a Start menu shortcut.
- Alert when a job completes or a stage fails, on Windows through the tray and on Linux through
  the desktop notification service.
- Publish a live signal per source in shared memory while recording on Windows. See
  `docs/live-signal.md`.

### Notes

- The optional CUDA add-on is tied to the tinto version. None is published for 0.3.4 yet, so
  transcription runs on CPU after upgrading.

## 0.3.3

### Added

- Show setup options in a terminal when running `tinto init`, including NVIDIA driver and GPU
  compatibility and the size of the optional CUDA download.
- Install the version-matched CUDA add-on with `tinto init --cuda` without modifying the profile,
  jobs, or models. Stable packages and normal CI use CPU builds.

## 0.3.2

### Added

- Ship CPU packages for Linux and Windows with local Whisper transcription, Silero speech
  detection, and sherpa-onnx speaker diarization.
- Include the isolated CUDA capability probe and backend loader for a future optional CUDA package.

### Changed

- Use local date and time with millisecond precision for new job and stage-run directory names.
  Show local wall times with explicit offsets in the CLI and generated Markdown, and keep stored
  timestamps in UTC. Existing IDs and runs remain accessible.

### Fixed

- Mark inference errors as stage failures and preserve the last committed checkpoint so resuming
  retries the failed window.
- Refuse to replace or uninstall tinto while an executable from that installation is running,
  including workers using another data directory.

## [0.3.0](https://github.com/mochapulse/tinto-transcribe-tool/compare/v0.2.0...v0.3.0) - 2026-12-20

The staged-jobs release: tinto records speech first and transcribes and labels speakers afterwards, with quality before speed. There is no migration from earlier versions: install it over the old one and start new recordings (jobs).

### Added

- Recordings are jobs (`~/.tinto/jobs/<id>/`) with three independent stages (record, transcribe, diarize). Each stage runs in its own process with its own state, percent and checkpoint, and can be stopped and resumed on its own. Transcribe and diarize runs are versioned and never overwrite earlier runs.
- New commands: `jobs`, `status <id>`, `start`, `stop` and `resume` with `--stage`, and `align <id>`, which merges speaker turns into the transcript.
- New `tinto serve` command: the commands as line-delimited JSON-RPC 2.0 over stdin/stdout for a future UI (no network port, no daemon; it exits when stdin closes without stopping stage workers), documented in `docs/serve-protocol.md`. Every command that produces a result also accepts `--json`.
- Model choice is driven by measured benchmark results: each machine gets one transcription model and one diarization model. `tinto init` and `tinto calibrate` use the shipped table (`bench-table.json`, now included in the release packages) and a short speed probe, then download only the winner (resumable, SHA-256 checked). The benchmark harness, corpus tooling and the final report are in `tools/bench`, `tools/data` and `docs/benchmarks/`.
- A sandbox build (`-DTINTO_BUILD_SANDBOX=ON`) exercises the whole pipeline with stand-in services and no audio device.

### Changed

- Installers (already able to install a branch build, update and uninstall since 0.2.0) now keep a single version: an install or update first removes every file of the previous version, and uninstall removes the install folder even when the executable is missing. They refuse a `TINTO_HOME` inside the install folder, keep an existing profile, and never touch `~/.tinto` or migrate data. `-n`/`--minimal` only skips the model downloads; there is no UI-less install option.
- The release packages now include `bench-table.json`, so a released `tinto init` uses the measured pick instead of the built-in default.
- `tinto stop` and `tinto status` without a job ID now exit 2 with `missing job ID`.
- Earlier data is not read and nothing is migrated: recordings, transcripts and job state written by earlier versions are not read; a job in an unsupported `job.json` format makes `status`, `start`, `resume`, `stop` and `align` exit 1 with an `ERROR` naming the job and the removal command (`jobs` lists it as invalid and exits 0), and a profile with removed keys (`quality_batch`, `quality_live`, ...) stops the command with an `ERROR` naming the key and the fix (exit 1) instead of being half-read.

### Removed

- The live and batch modes and every real-time path: `record --mode`/`-m`, `--quality`/`-q`, `--lang`/`-l`, `--threads`/`-t`, `--out`/`-o`, `--diarize`/`-D`, and the old `diarize` command. They now fail with exit 2.

## [0.2.0](https://github.com/mochapulse/tinto-transcribe-tool/compare/v0.1.1...v0.2.0) - 2026-12-18

- Installers can install the latest CI package of a branch or of main (`--branch`, `--main`; `-Branch`, `-Main`), update only when a newer release exists (`--update`), and uninstall while keeping `~/.tinto` (`--uninstall`).
- Fix parsing of single-line GitHub API JSON when installing branch packages.
- Added the staged-jobs and model benchmark plan and agent skills (documentation only; no recorder change).
## [0.1.1](https://github.com/mochapulse/tinto-transcribe-tool/releases/tag/v0.1.1)

- Reduce repeated speech detection work during long pauses without cutting an unfinished utterance or moving its timestamps.
- Add a regression test for silence and deferred speech, plus [benchmark results and fixture downloads](docs/benchmarks/) for future comparisons.
- Document the tested CPU choices in the [platform guide](docs/platform-handoff.md). Start with `small` on Windows and use `base` on a CPU-only Arch machine when `small` cannot keep up. Automatic profiling and bundled model presets are unchanged.

CUDA acceleration and simultaneous-speaker separation remain experiments. Speaker labeling after recording is supported and does not separate overlapping audio.

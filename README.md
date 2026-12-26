# tinto

> **T**ranscribe **IN**, **T**ext **O**ut — a passive, local meeting recorder
> and transcriber. (*tinto*: black coffee, Colombian style.)

Capture audio on your own machine, keep only what actually contains speech, and
process it later into Markdown transcripts and speaker labels. Built as context
fuel for AI, note-taking, and a searchable record of what was said.

## How it works

```
 default mic + sink monitor     VAD gate:                  job on disk
        │                   is someone talking?        ~/.tinto/jobs/<id>/
        ▼                        ▼                            ▼
  ┌───────────┐  audio   ┌──────────────┐  speech   ┌──────────────────┐
  │  Capture  │ ───────▶ │  Gate (VAD)  │ ────────▶ │ record stage     │
  └───────────┘          └──────────────┘           └──────────────────┘
                               │ noise / silence → discard      │ audio.wav
                                              ┌─────────────────┴───────┐
                                         transcribe stage         diarize stage
```

1. **Capture** — passively, two streams by default: the system output (what you
   hear) and your microphone (what you say). It never takes over your audio
   devices or interrupts playback.
2. **Gate** — a voice-activity detector keeps speech and discards silence/noise.
3. **Stages** — every recording is a job. The record stage writes the speech-only
   audio; the transcribe and diarize stages run later, each as an independent,
   resumable process (see [Usage](#usage)).

Transcription runs **locally**, tuned for **Latin American Spanish (Colombia)**,
with the best model that fits the machine and no real-time requirement.

## Install

The installers detect the platform, install missing system prerequisites, verify
the GitHub Release archive, and run `tinto init`. No compiler is needed.

**Debian-based or Arch-based Linux (x86_64)**

```sh
curl -fsSL https://raw.githubusercontent.com/mochapulse/tinto-transcribe-tool/main/install/install.sh | bash
```

**Windows 11 (x64 PowerShell)**

```powershell
irm https://raw.githubusercontent.com/mochapulse/tinto-transcribe-tool/main/install/install.ps1 | iex
```

`tinto init` calibrates this PC: quality comes from the shipped `bench-table.json`, and
calibration measures speed only. It downloads the small probe model and a short clip, times
the probe, predicts every candidate's speed, and downloads only the winning transcription
model plus Silero VAD and the speaker-labeling models. Downloads resume after an
interruption and are checked against their SHA-256 before they are published. Without
network, or when anything fails, `init` uses the built-in default pick and says so; the
profile records the `decision_source` (`calibration`, `bench-table` or `builtin`).
`tinto calibrate` re-runs the selection (`--lazy` picks without downloading, `--verify` checks
the winner's real speed, `--clip <wav>` uses a local clip).
Use `tinto health` for a quick setup check and `tinto doctor` for details; with a profile they check
the VAD, the diarization models and the profile's own transcription model (a model still pending after
`--lazy` is reported as pending, not as a failure).
Use the installer’s `-n` option or `tinto init -n` to skip calibration and model downloads.

In a terminal, `tinto init` displays CUDA status and offers the optional download on compatible
systems. Use `tinto init --cuda` to install CUDA separately while keeping the existing profile,
jobs, and model cache. The stable Linux and Windows packages run on CPU out of the box.
See [the CUDA add-on guide](docs/cuda-addon.md) for compatibility and removal.

### Local inference

The Linux and Windows 11 base packages run Whisper transcription, Silero speech detection,
and speaker diarization on the CPU. Whisper can use the optional CUDA add-on described above.
Use `tinto health` to check your models and audio devices.

<details>
<summary>Installer options (test a branch, update, uninstall)</summary>

| Linux (`install.sh`) | Windows (`install.ps1`) | Effect |
| --- | --- | --- |
| `-n`, `--minimal` | `-Minimal` | Skip the model downloads |
| `-v`, `--release TAG` | `-Release TAG` | Install a specific release |
| `--main` | `-Main` | Install the latest CI package of `main` |
| `--branch NAME` | `-Branch NAME` | Install the latest CI package of a branch |
| `-p`, `--package FILE` | `-Package FILE` | Install a local archive with its `.sha256` |
| `--prefix DIR`, `-s` | `-Prefix DIR` | Choose the install location (`-s`: system-wide, Linux) |
| `--update` | `-Update` | Install the latest release only if newer |
| `--uninstall` | `-Uninstall` | Remove tinto; `~/.tinto` is kept |

On Windows, quit the tray from its menu before an update or uninstall.

An installed copy updates itself with `tinto update` (also `tinto upgrade` or `tinto -u`), which runs the installer
with `--update` for the folder it is installed in.

Upgrades replace the install and never migrate data. An install or update first removes every
file of the installed version (the `tinto` folder: binaries, libraries and licences, and the
command link or PATH entry), then installs the new one; there is no UI-less install. Your data
under `~/.tinto` (or `$TINTO_HOME`: jobs, audio, transcripts and the profile) is never deleted or
rewritten by the installers, and an existing profile is kept. tinto does not read files of an
older format: a profile or job written by an older version stops the command with an `ERROR` that
names the file or key and the fix (delete it, or run `tinto init` for a new profile), and nothing
is converted.

CI publishes every pushed branch as a rolling pre-release named `branch-<name>` (characters
outside `A-Za-z0-9._-` become `-`), with the same checksum-verified package as a release. A piped
`irm | iex` cannot take parameters; use `TINTO_BRANCH`, `TINTO_RELEASE`, `TINTO_PREFIX`,
`TINTO_UPDATE=1`, `TINTO_UNINSTALL=1`, or `TINTO_MINIMAL=1` instead, for example
`$env:TINTO_BRANCH = 'feat/mybranch'; irm <install.ps1 url> | iex`.

</details>

<details>
<summary>Build from source</summary>

From a developer shell with CMake, a C++ compiler, Ninja, and Git:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DTINTO_WITH_DIARIZATION=ON
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix stage --component TintoRuntime
```

The staged directory contains the executable and any required runtime libraries.
Run its `tinto init` to prepare the local profile and models. Omit the
diarization option for a build without speaker labeling.

CI does not build CUDA. To build the `ggml-cuda` backend, see
[`docs/cuda-addon.md`](docs/cuda-addon.md). Use the Visual Studio 2022 C++ toolchain on Windows and a
host compiler from NVIDIA's supported range on Linux.
[NVIDIA's Windows compiler guide](https://docs.nvidia.com/cuda/archive/13.1.1/cuda-installation-guide-microsoft-windows/index.html#system-requirements) ·
[NVIDIA's Linux compiler guide](https://docs.nvidia.com/cuda/archive/13.1.1/cuda-installation-guide-linux/index.html#host-compiler-support-policy)

Building needs CMake 3.16 or newer. The test suite needs CMake 3.19 or newer (its scripts use
`string(JSON)`); with an older CMake configure with `-DBUILD_TESTING=OFF`.

</details>

## Usage

```sh
tinto init                                 # write the profile, calibrate this PC and download the picked model
tinto calibrate                            # re-measure this PC's speed and update the model pick
tinto health                               # check the setup
tinto doctor                               # verify checksums and show diagnostics
tinto record                               # record speech into a new job; prints its ID
tinto record --process                     # transcribe during recording and diarize after both stages finish
tinto jobs                                 # every job with the state and percent of each stage
tinto status <id>                          # one job in detail
tinto record --name "Project meeting"      # record into a named job
tinto rename <id> --name "Project meeting" # set or change a job's name
tinto delete <id>                          # move a job to the trash
tinto delete <id> transcript               # ... only its transcripts (or: audio)
tinto restore <id>                         # bring the newest deletion back
tinto start <id> --stage transcribe        # may run while the recording continues
tinto stop <id> --stage record             # finish the recording
tinto resume <id> --stage transcribe       # continue a paused or interrupted stage
tinto start <id> --stage diarize           # label speakers; independent of the transcript
tinto align <id>                           # merge the speaker labels into the transcript
tinto serve                                # JSON-RPC over stdin/stdout, for a UI (see docs/serve-protocol.md)
tinto help <command>
```

Every command that produces a result also takes `--json` and prints it as one line of JSON
instead of text, for example `tinto status <id> --json`; `tinto serve` returns the same documents.

Quality comes before speed: nothing is transcribed or labelled in real time. Every
recording is a **job** with three independent stages, `record`, `transcribe` and
`diarize`, each in its own background process with its own state
(`pending | running | paused | complete | failed`), percent and checkpoint:

- `record` captures speech only (the speech gate drops silence) into
  `~/.tinto/jobs/<id>/audio.wav`, with `timemap.json` mapping each chunk to its
  wall-clock time. Only one recording can run at a time. `tinto stop <id> --stage
  record` finishes it.
- `transcribe` reads `audio.wav` at its own pace, never past the recorded audio, so it
  can run while recording continues. `--model` selects a ggml file or `base`,
  `small`, `medium` or `turbo`; without it the transcription model in
  `~/.tinto/profile.json` is used (precedence: flag, profile, built-in default). The
  models a job used are recorded in its `job.json`. `--lang` sets the language.
- `diarize` labels speakers from `audio.wav` alone. `tinto align <id>` is a separate,
  cheap step that merges the speaker turns into the transcript
  (`diarize/<run>/aligned.md`) and can be repeated.
- `tinto stop <id> --stage <stage>` signals only that stage's worker. Transcribe and
  diarize pause and keep a checkpoint; `tinto resume <id> --stage <stage>` continues
  without redoing finished work. Stopping or crashing one stage never touches
  another. A worker that died while `running` is shown as `failed (interrupted)` and
  can be resumed. A recording cannot be resumed: when its worker dies, transcription and
  diarization process the audio it had saved and finish. Commands that read the job (`jobs`,
  `status`) start a stage the dead worker had not started yet, and mark as failed a worker
  that died before it could begin.
- Every transcribe or diarize run is immutable and versioned under
  `transcribe/<run>/` or `diarize/<run>/`. Starting a finished stage again (for
  example with another `--model`) creates a new run and leaves the previous one
  untouched.

New job and stage-run IDs use the local date and time with three millisecond digits
(`2026-12-21_08-19-34.123`). Existing IDs continue to work. The CLI and generated
Markdown show local wall times with explicit offsets, while stored metadata retains UTC.
Aligning a run preserves the transcript's wall times even after a change to the machine's time zone.

A job has a display name, shown by `tinto jobs` and `tinto status` next to its ID.
Set it with `tinto record --name`; without it a new job is named `Untitled_<n>`, with a number
that is never reused. Jobs stored earlier without a name stay unnamed. Change a name at any
time with `tinto rename`, also while stages run; nothing else about the job changes, and
commands still take the ID. A name is
plain Unicode text of at most 120 characters (code points), not blank and without control
characters.

`tinto delete` moves a whole job, its transcripts (every run and aligned transcript) or its
audio to `~/.tinto/trash/`, without asking; it is refused while a worker of the job runs.
`tinto restore <id> [transcript|audio]` brings the newest deletion back and never overwrites
existing data. Without its audio a job cannot be transcribed or diarized. Entries older than 15
days are removed for good by the next `tinto` command; nothing is removed while none runs. Each
entry's `entry.json` records when it was deleted.

Exit codes: `0` success, `1` the operation failed (unknown job, stage in the wrong
state, runtime error), `2` usage error. The old live options (`record --mode`,
`--quality`, `--lang`, `--threads`, `--out`, `--diarize`) and the old `diarize`
command were removed and are rejected with exit code 2. `stop` and `status` now
take a job ID and keep working per job.
`record -f` stays in the foreground and stops on Ctrl+C. All data lives under
`~/.tinto/`.

By default, `record` mixes the default output and a non-Bluetooth microphone
on a shared timeline. On Windows it reads the output via WASAPI loopback. On
Linux it reads the default PulseAudio/PipeWire sink monitor. If a default
source is unavailable or the input transport is unverified, the other source
can still record. To override the defaults:

- `--source system` captures only the system output.
- `--source input` captures only the default safe input.
- `--source both` requires both sources at startup.
- `--device NAME` selects an input by name. Selecting a Bluetooth microphone
  can lower playback quality. It records only that input unless combined with
  `--source both`.

On Windows, a recording also shares a live signal of each source in memory, so that a viewer can
draw its waveform. No audio leaves the machine; see [docs/live-signal.md](docs/live-signal.md).

## Windows tray

The Windows package includes `tinto-tray.exe`, a notification-area icon that offers what the CLI
does in one small panel: record, the jobs and their stages, align, delete and restore, calibrate,
setup and the CUDA add-on, health and doctor, and update. Open it from the Start menu (**tinto**);
a `tinto record` also starts it when it is not running. Closing it leaves recordings and processing
running. A model file of your own (`--model <path>`) and values outside its lists (other
languages, thread counts or speaker counts) are chosen on the command line. See [ui/tray/README.md](ui/tray/README.md).

It drives the same jobs through `tinto serve`. Linux has no graphical interface yet.

## Desktop alerts

tinto tells you when a job completes (recording, transcript and speaker labels all done) and when
a stage fails. An alert names the job and never carries transcript text.

- **Linux:** the stage worker sends it to your desktop's notification server
  (`org.freedesktop.Notifications` on the session D-Bus). It needs `libsystemd.so.0` at run time;
  it is not a package dependency. Without it, a session bus or a notification server, the job is
  unaffected and the stage log says `notification not delivered: <reason>`. A worker that is
  killed or crashes cannot report its own failure: the next tinto command that reads the job
  (`jobs`, `status`, `stop`, `start` or `resume`) sends that alert, once.
- **Windows:** the tray shows it, so there are no alerts while the tray is not running.

## Speaker labels

The release builds include the optional local speaker engine. For source builds,
enable `-DTINTO_WITH_DIARIZATION=ON`. `tinto init` installs both speaker
models whenever the engine is enabled. An install updated from 0.3.6 or older keeps labelling
speakers with its previous segmentation model; run `tinto init` to download the newer one (6 MB).

```sh
tinto record
tinto stop <id> --stage record
tinto start <id> --stage transcribe
tinto start <id> --stage diarize
tinto align <id>
```

Diarization reads the speech-only `audio.wav` of the job and does not wait for the
transcript. `align` writes a labelled copy of the transcript next to the diarize run;
the transcript and the audio stay unchanged. Labels such as `Speaker 1` apply only
to that job. Each sentence gets its own label, and neighbouring sentences of one speaker form one
block; transcripts made before 0.3.6 are labelled per 30-second window. A block can show two labels
when it spans both voices, or `Unknown speaker` when no turn matches. `tinto start <id> --stage diarize
--speakers 2` fixes the speaker count when it is known. Without it tinto counts the voices itself
and does not count one with very little speech (under 1% of the speech, between 5 and 30 seconds) as
a speaker. It first reads a recording longer than 20 minutes in blocks of at most 20 minutes, which
bounds the memory it needs, and then matches the voices across the whole recording.

## Platforms

Windows 11, Debian-based Linux and Arch-based Linux, with one package per platform.

## Status

The shared CLI pipeline runs in the foreground or as a background worker on
Windows and Linux. `stop` waits for the worker to finish or pause its stage.
See [`plans/`](plans/) for the full design and [`AGENTS.md`](AGENTS.md) for
conventions. The `examples/` directory holds hardware-validation probes.

## Contributing

- **[`plans/`](plans/)** — the full implementation plan and design decisions, including the [staged-jobs revision](plans/2026-12-19_staged-jobs-plan-revision.md).
- **[Model selection](docs/bench-table.md)** (final table and its known gaps; [benchmark report](docs/benchmarks/2026-12-20-staged-jobs-model-benchmark.md)), the [benchmark harness](tools/bench/README.md), the [benchmark corpora](tools/data/README.md) and the
  [sandbox](tools/sandbox/README.md) (the whole flow on audio files with no device and no sound).
- **[Platform handoff](docs/platform-handoff.md)** — verified Windows state, CPU-only Arch setup, and links to the archived benchmarks.
- **[`AGENTS.md`](AGENTS.md)** — conventions, starting with the language rule
  (everything we build is English; we talk in Spanish).

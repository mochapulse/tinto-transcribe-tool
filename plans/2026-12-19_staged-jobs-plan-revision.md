# tinto — Plan revision: staged jobs

- **Created:** 2026-12-19 (America/Bogota, UTC−05)
- **Descriptor:** Records the staged-jobs redesign (record, transcribe, diarize as independent
  stages over a job) and the model-selection design that supports it. It supersedes parts of
  [`2026-11-24_1615_implementation-plan.md`](2026-11-24_1615_implementation-plan.md) (§4, §5, §7,
  §8, §9, §14; each is marked there with a pointer to this file).
- **Source of decisions:** the ODD plan [`odd/pipeline/staged-jobs/`](../odd/pipeline/staged-jobs/2026-12-18_17-58_staged-jobs.md)
  (revision 6; decisions D1-D14, answers Q1-Q11). That file is the full record; this one is the
  design summary the rest of the repository points to.

**Local timestamp follow-up:** [Local timestamp names and presentation](2026-12-21_031_human-timestamps-plan.md)
use the system time zone and preserve the absolute creation timestamps used to order jobs.
The [distribution plan](../odd/inference/cuda/2026-12-20_11-28_cuda-autodetect-v031.md#revision-2--cpu-first-release-and-optional-cuda-download)
sets a CPU-first 0.3.2 release, with a separate CUDA download through an interactive `tinto init`
in [0.3.3](../odd/inference/cuda/2026-12-21_18-20_cuda-init-v033.md). The menu checks the
driver and device using an isolated helper, then offers the version-specific download.
The add-on is staged and verified under the tinto data directory. The same helper tests
whether the installed backend is usable. Whisper
selects the backend at engine initialization. Setup and health expose CUDA capability, and job
status reports the last committed transcription backend. The shipped CPU model table continues
to drive model selection.

The [automatic processing follow-up](../odd/release/scope/2026-12-21_22-11_v034-plan.md)
adds an explicit recording option that starts the independent transcription worker and
schedules offline diarization after both upstream stages complete.

The [0.3.4 desktop plan](../odd/release/scope/2026-12-21_22-30_v034-desktop-integration.md)
proposes a Windows notification-area client over `tinto serve`, native Linux desktop
notifications, and a [shared icon and palette](../src/branding/README.md).

## Philosophy

Quality over real time. tinto records now and processes later with the best model that fits the
machine. There are no performance modes (no `live`/`batch`), no real-time transcription on any
machine, no RTF requirement, and no legacy CLI (D4, D9, D14). The invariants in `AGENTS.md`
(passive capture, one shared core, platform-agnostic, data under `~/.tinto/`, config precedence
flag > profile > default, local by default) are unchanged. D10 adds one: models run only through
whisper.cpp (ggml) or sherpa-onnx / ONNX Runtime; there is no Python in the product or the
benchmark.

## Job store layout

Every recording is a job with a unique ID under `$TINTO_HOME/jobs/<id>/`
(`~/.tinto/jobs/<id>/` by default):

```
job.json            # version, id, created, config snapshot (models used), per-stage
                    # {state, percent, checkpoint, error, pid}, committed-frames watermark
audio.wav           # speech only (VAD gate drops silence), 16 kHz mono
timemap.json        # per speech chunk: WAV offset -> wall-clock time (D5)
transcribe/<run>/   # run.json, segments, transcript.md; `latest` pointer
diarize/<run>/      # run meta, speaker turns, aligned.md; `latest` pointer
```

`job.json` is written atomically (temp file and rename) and carries a `version` field, as does
`timemap.json`, so later format changes are migrations. A cross-process advisory lock per stage
prevents two workers on one stage. Worker logs are in `~/.tinto/logs/<id>-<stage>.log`.

## Stage states and the growing WAV

States: `pending | running | paused | complete | failed`, with only valid transitions. A stage
that `job.json` calls `running` but whose worker is gone is shown as `failed (interrupted)` and can
be resumed. Record publishes a committed-frames watermark; transcribe never reads past it, reports
percent against the watermark while recording, and reaches 100 only when record is `complete`.
Transcribe and diarize store a checkpoint and resume from it, never from zero. Record cannot be
resumed; `tinto stop <id> --stage record` finishes the recording.

## Stage isolation (D13)

Each stage is its own process. Stopping or crashing one never touches another stage or another job.
Model stages depend only on `audio.wav`: at start the WAV is validated (header, length against the
committed watermark, checksum once record is `complete`), and a corrupted WAV fails every dependent
stage with a clear error, without retry or guessing. Diarize does not wait for the transcript;
`tinto align` is a separate, cheap merge that can be repeated.

## Versioned, immutable runs (D12)

Every transcribe or diarize run, and every benchmark run, has a run ID and is never overwritten.
It records its inputs and context: audio SHA-256, model identifier and file hash, settings, tinto
version and git commit, hardware profile and timestamps. `latest` is only a pointer. Starting a
finished stage again (for example with another `--model`) creates a new run and leaves the previous
one untouched.

## CLI (D14)

`init`, `calibrate`, `record`, `jobs`, `status <id>`, `start|stop|resume <id> --stage
record|transcribe|diarize`, `align <id>`, `health`, `doctor`, `help`. The old `record --mode`,
`--quality`, `--lang`, `--threads`, `--out` and `--diarize` options and the old `stop`/`diarize`
semantics are removed and rejected with exit code 2. Exit codes: 0 success, 1 operation failed,
2 usage error. `Profile` no longer has `quality_live`, `quality_batch`, `threads_live` or
`window_sec`; it holds one transcription model and one diarization model (and VRAM), recorded in
each job's config snapshot.

## Model selection

**Eligibility (D10, Q9, Q10).** A candidate is eligible only if it runs through whisper.cpp (ggml)
or sherpa-onnx / ONNX Runtime. Others (Parakeet and Canary `.nemo`, Qwen3-ASR and Granite
safetensors, pyannote community-1, DiariZen, Sortformer) are listed as `not-eligible`, not silently
dropped, and are revisited only if a published ONNX or ggml export appears. For now: Whisper
variants for transcription and the sherpa-onnx baseline for diarization.

**Fit gate.** Peak RAM and VRAM measured during a run must stay within about 80% of the machine's
free budget; otherwise the candidate is reported `does-not-fit`.

**Selection rule (D9, Q6).** One pick per stage, among models that fit: best WER, then the fastest
within 5% relative WER; ties go to the smaller model. Speed is never a gate. The full table is
reported, not only the pick. WER uses a fixed normalization (`norm-v1`); numbers are compared only
inside one protocol. Details: [`tools/bench/README.md`](../tools/bench/README.md).

**Test data (D6, D7, D8).** No labelling, no human-in-the-loop, no fine-tuning. Tiers: A private
real recording with an approximate `silver` reference; B Spanish-dominant talks and conversations
(about 90% Spanish, 10% English terms); C noisy and overlapping audio, including clean references
mixed with noise at fixed SNRs; D accent controls and the AMI leaderboard reference. Corpora go to
`~/tinto-bench-data/`, outside the repository, and are never committed (see
[`tools/data/README.md`](../tools/data/README.md)).

**Calibration on a new PC (D11).** Quality comes from the shipped `bench-table.json` (see
[`docs/bench-table.md`](../docs/bench-table.md)); calibration measures speed only and is
probe-only: `tinto init` / `tinto calibrate` detect hardware (including VRAM), filter by fit, pick
finalists by WER, download the small probe model (`ggml-base-q5_1`) and a short clip, time the
probe, predict each finalist's speed with separate scale factors for CPU and GPU, apply the
selection rule, then download only the winner (resumable, SHA-256 checked, in `~/.tinto/models/`).
`--verify` measures the winner's real speed and falls back to the next finalist if it is more than
2x slower than predicted; `--lazy` picks without downloading. Without network, or on any failure,
the built-in default pick is used and the profile records the `decision_source` (`calibration`,
`bench-table` or `builtin`).

## Status and open items

The [0.3.0 release checklist](../odd/pipeline/staged-jobs/2026-12-18_17-58_staged-jobs.md) records
the staged pipeline, the measured model table, the benchmark report, the installers, and the
stdio JSON-RPC API shipped with 0.3.0. The chosen transcription model is Whisper, so the
conditional ONNX transcription task did not apply.

Native Windows 11 remains the reference machine for hardware checks. Earlier tests opened and
stopped the microphone and loopback successfully, with microphone speech through VAD still
unverified. The plans above track the 0.3.2 CPU release and local timestamp verification. The
terminal setup and optional CUDA package follow the release checkpoint.

## Risks

The persisted formats are new, so changes become migrations (keep the `version` fields). The WAV
has one concurrent writer and one reader, so the watermark contract is the guard. Large models
raise RAM and disk needs: `status` shows the model used and failures are reported clearly.

## 2026-12-24: desktop releases

The desktop scope ships as 0.3.4 to 0.3.7, and the Windows UI is hand-written Win32, Direct2D and
DirectWrite. See revision 7 of
[the desktop plan](../odd/release/scope/2026-12-21_22-30_v034-desktop-integration.md).

## 2026-12-25: the tray is the Windows interface

From 0.4.0 the notification-area tray offers what the CLI does, and no separate desktop UI is built
for Windows. This replaces the "native desktop UI" planned for later on that system. Linux has no
tray: a floating window app with the same design and size is planned as the next phase. Both reach
the logic only through `tinto serve`. See
[the tray plan](../odd/ui/tray/2026-12-25_14-20_full-cli-tray.md).


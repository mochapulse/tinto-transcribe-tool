# Changelog

## Unreleased

- Recordings are now jobs with three independent stages (record, transcribe, diarize), each in its own process with its own state, percent and checkpoint. Transcribe and diarize runs are versioned and never overwrite earlier runs.
- New commands: `jobs`, `status <id>`, `start`, `stop` and `resume` with `--stage`, and `align <id>`. Quality comes before speed: nothing runs in real time.
- Removed the legacy live CLI: `record --mode`, `--quality`, `--lang`, `--threads`, `--out`, `--diarize`, and the old `diarize` command. Performance modes (live/batch) are gone; each machine has one transcription model and one diarization model.
- `tinto init` and `tinto calibrate` pick the model from the shipped benchmark table and a speed probe, then download only the winner (resumable, SHA-256 checked).
- Installers now replace the installed version: every file of the previous version is removed before the new one is installed, `~/.tinto` and an existing profile are never touched, and there is no UI-less install. Upgrades never migrate data.
- Removed reading of older formats: a profile with removed keys (`quality_batch`, `quality_live`, ...) or a `job.json` that does not match the job store format now stops the command with an `ERROR` naming the file or key and the fix (exit 1) instead of being half-read.
- New `tinto serve` command: the commands as line-delimited JSON-RPC 2.0 over stdin/stdout for a UI (no network port, no daemon; exits when stdin closes without stopping stage workers), documented in `docs/serve-protocol.md`. Every command that produces a result also accepts `--json`. `serve` refuses request lines over 16 MiB or nested deeper than 256 levels with an `invalid_request` error and keeps serving.
- Added a model benchmark harness and benchmark corpus tooling (`tools/bench`, `tools/data`), and installer options for branch builds, updates and uninstall.

## [0.1.1](https://github.com/mochapulse/tinto-transcribe-tool/releases/tag/v0.1.1)

- Reduce repeated speech detection work during long pauses without cutting an unfinished utterance or moving its timestamps.
- Add a regression test for silence and deferred speech, plus [benchmark results and fixture downloads](docs/benchmarks/) for future comparisons.
- Document the tested CPU choices in the [platform guide](docs/platform-handoff.md). Start with `small` on Windows and use `base` on a CPU-only Arch machine when `small` cannot keep up. Automatic profiling and bundled model presets are unchanged.

CUDA acceleration and simultaneous-speaker separation remain experiments. Speaker labeling after recording is supported and does not separate overlapping audio.

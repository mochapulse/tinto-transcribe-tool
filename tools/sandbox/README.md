# tinto-sandbox

The sandbox runs the `app/` use cases with stand-ins injected, so the whole record,
transcribe, diarize and align flow works on audio **files** with no audio device and no sound.
It is a development and test tool: off by default, never installed, never in a release archive.

```
cmake -S . -B build -DTINTO_BUILD_SANDBOX=ON
cmake --build build --target tinto-sandbox
```

`tinto-sandbox` is the `tinto` command line (`jobs`, `status`, `start`, `stop`, `resume`,
`align`, ...) wired to the stand-ins, plus the commands below. Detached stage workers are
re-runs of `tinto-sandbox`, never of the shipped `tinto`. The sandbox never opens a microphone
or a loopback device: plain `record` fails with "the sandbox has no audio device".

## Commands

| Command | What it does |
| --- | --- |
| `record-from-file <wav>` | Runs the **real** record stage (mixer, VAD gate, time map, `audio.wav` writer) fed from the WAV through the file audio source, in the foreground. Prints the job ID. The recording ends when the file ends. Needs the Silero VAD model in `$TINTO_HOME/models/`, like any recording. |
| `make-job <wav> [--pending]` | Builds a job whose `audio.wav` is the file (16 kHz mono), with no VAD and no recording. The record stage is `complete`, or `pending` with `--pending`. Prints the job ID. |
| `scenario stop-resume <wav>` | Starts a transcription worker, stops it (expects `paused`), resumes it and waits for `complete`. |
| `scenario crash <wav>` | Starts a transcription worker, kills it, expects the stage reported `failed` and interrupted with the other stages untouched, resumes it and waits for `complete`. |
| any `tinto` command | `start <id> --stage transcribe`, `align <id>`, `status <id>`, ... behave as in `tinto`. |

Options (before the command; they reach the workers through the environment):

| Option | Environment | Meaning |
| --- | --- | --- |
| `--models fake\|real` | `TINTO_SANDBOX_MODELS` | `fake` (default) runs deterministic stand-in models. `real` runs the real whisper.cpp and sherpa-onnx models, so inference runs for real on file audio (`--model <ggml file>` selects the transcription model). |
| `--delay-ms N` | `TINTO_SANDBOX_DELAY_MS` | Delay of every fake transcription window and diarization chunk, so a stage can be stopped or killed while it runs. Scenarios default to 300. |

## Notes

- All data goes under `$TINTO_HOME` (default `~/.tinto`); point it at a scratch directory.
- The first 20 s of a file given to `record-from-file` are delivered at once and the rest in real
  time (the capture mixer holds 30 s), so short files replay quickly.
- Real microphone and loopback capture are outside the sandbox and need a device.

## Tests

With `-DTINTO_BUILD_SANDBOX=ON` ctest also runs `sandbox-fake-flow`, `sandbox-scenarios`,
`sandbox-not-installed` and, when `-DTINTO_TEST_VAD_MODEL=<ggml-silero file>` is set,
`sandbox-record-from-file` (record from a synthetic WAV, check the speech-only duration and time
map, then transcribe, diarize and align; it also runs real inference when `TINTO_TEST_ASR_MODEL`
is set). The WAV inputs are synthesized by `tests/sandbox/make-test-wav`; no audio is committed.

## Design

Dependency rule: `core <- app <- cli, ui, sandbox`. The sandbox sources include `tinto/app/`
headers only (enforced by `tests/check-layering.cmake`); the fake models, the file audio source
(`app/file_source.hpp`) and the WAV import (`app/audio_import.hpp`) plug in through `app/`. The
executable also links the `cli` library for the command line and worker re-entry.

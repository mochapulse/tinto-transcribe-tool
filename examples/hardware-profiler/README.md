# hardware-profiler — prototype of the CLI `init` step

Explores the machine, decides per-machine defaults, and writes a profile so
casual users never have to pass flags. This is the prototype of what the real
CLI runs once at global install (`tinto init`).

Runtime precedence: **CLI flag > machine profile > built-in default**.

## Run

```sh
./arch-09-profile.sh
# writes ~/.tinto/profile.json  (override root with $TINTO_HOME)
TINTO_HOME=/tmp/tinto ./arch-09-profile.sh   # custom root
```

## What it does

1. Detects OS/distro, CPU, physical cores vs logical threads, RAM, AVX2, GPU/accel.
2. Picks defaults (model + threads per mode, window, storage, lang, backend).
3. Writes a JSON profile and prints the reasoning.

## Heuristic (decision table)

This shell script is the original prototype and still writes the old live/batch
fields. The product (`tinto init`, `DetectAndDecide()`) no longer does: there is no
live mode and no performance modes (plan D9), so each machine gets exactly one
transcription model and one diarization model.

1. **Measured pick.** If a `bench-table.json` is available (`$TINTO_BENCH_TABLE`,
   `~/.tinto/bench-table.json`, or next to the installed binary) `init` looks up the
   detected hardware (RAM, VRAM, accelerator) in it, per stage: drop candidates that do
   not fit (peak RAM/VRAM above 80% of the machine's), keep those within 5% relative error
   of the best, and pick the fastest (ties go to the smaller model). No RTF gate.
   Format: [docs/bench-table.md](../../docs/bench-table.md).
2. **Built-in default table** (no table, or nothing fits): GPU or >= 8 cores ->
   `large-v3-turbo`, 4-7 cores -> `small`, fewer -> `base`; under 3 GB RAM -> `base`.
   Diarization is always the sherpa-onnx baseline. `init` prints which source decided.

`profile.json` records `vram_mb`, `transcription_model`, `diarization_model` and
`decision_source`. Older profiles that still hold `quality_live`, `quality_batch`,
`threads_live` or `window_sec` keep reading: the removed keys are ignored and
`quality_batch` is read as the transcription model.

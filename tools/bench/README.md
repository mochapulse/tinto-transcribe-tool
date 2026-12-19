# Model benchmark harness

Repeatable harness that runs candidate models over the same audio and records one immutable run
per execution, keyed by the machine's hardware profile. Plan: `odd/pipeline/staged-jobs/`
(T13, "Model benchmark field", D6-D12). C++17 only, no Python (D10). Not part of the shipped core.

```sh
cmake -S . -B build -DTINTO_BUILD_BENCH=ON      # off by default
cmake --build build
ctest --test-dir build -R bench                 # metrics, results file, selection rule
build/tools/bench/bench-run fake audio.wav reference.txt --results-dir tools/bench/results
```

`bench-run <runner> <wav> <reference> [--results-dir DIR] [--model-file FILE] [--model-id ID]`

* Runners today: `fake` (echoes the reference) and `fake-diarize` (echoes reference turns, where the
  reference is lines `start end speaker`). Real runners (whisper.cpp, sherpa-onnx) implement
  `tinto::bench::Runner` (`include/bench/runner.hpp`) in later tasks.
* Exit code: 0 recorded and fits, 1 usage or I/O error, 2 recorded as `does-not-fit` or `error`.

## Text normalization (`norm-v1`)

Applied identically to reference and hypothesis before WER. Changing it requires a new version
string, because numbers are only comparable inside the same protocol.

1. Lowercase (ASCII and Latin-1 letters).
2. Accents folded: a e i o u with acute/grave/circumflex/diaeresis, c-cedilla, y-acute become the
   plain letter. **n-tilde is kept**, because it changes the word (ano / año).
3. Punctuation, symbols and whitespace separate words; punctuation never creates tokens.
4. Apostrophes are removed without a space (`don't` -> `dont`).
5. Numerals are **not** converted (`veinte` and `20` are different words). A `.` or `,` between two
   digits is dropped (`1.000` -> `1000`, `3,5` -> `35`).

## Metrics

* **WER** = (substitutions + deletions + insertions) / reference words, by minimum edit distance on
  normalized tokens. May exceed 1. An empty reference scores 0 for an empty hypothesis, else 1.
* **RTF** = wall time of the run (model load excluded; `load_sec` is reported separately) / audio duration.
* **DER** = (miss + false alarm + confusion) / reference speaker-time, on a 10 ms grid, with an
  optimal one-to-one speaker mapping (Hungarian); optional collar, default 0. Overlap counts per speaker.
* **Speaker-count error** = |hypothesis speakers - reference speakers|.
* **English-term error rate** counts only reference tokens in a small built-in English lexicon
  (`IsEnglishTerm`, `src/text.cpp`; words that are also Spanish are excluded): the fraction of them
  substituted or deleted. `null` when the reference has none. **English share** is the fraction of
  reference tokens in that lexicon. It is a heuristic, not a language identifier.
* **Peak RAM**: process resident set sampled every 20 ms (`/proc` on Linux, `GetProcessMemoryInfo` on
  Windows). **Peak VRAM**: growth of used VRAM over the baseline before the run, from `nvidia-smi`
  (sampled about every 200 ms); `null` when `nvidia-smi` is absent.

## Fit gate and selection

* Fit gate: peak RAM and peak VRAM must stay within **80%** of the free RAM / VRAM measured before the
  model was loaded; otherwise the run is recorded with status `does-not-fit`. A budget that cannot be
  measured is not gated.
* Selection (`Select`, plan D9/Q6): among status `ok`, best WER (DER for diarization); then the
  fastest (lowest RTF) among those within **5% relative** of the best; equal speed goes to the smaller
  model. `does-not-fit` and `error` runs are listed but never picked.
  Aggregation across audio tiers is the job of the full-run task, not of this skeleton.

## Results store (D12)

```
<results-dir>/<machine_key>/machine.json        hardware: cpu, threads, ram_gb, gpu, accel, vram_mb
<results-dir>/<machine_key>/runs/<run_id>.json  one file per run, created exclusively, never rewritten
<results-dir>/<machine_key>/latest.json         pointer to the newest run (the only rewritten file)
```

`machine_key` is `m-` plus 12 hex characters of SHA-256 over the hardware fields. Hardware comes from
`tinto::DetectAndDecide()` (same detection as `tinto init`) plus total VRAM from `nvidia-smi`.
Each run records `schema_version`, audio and reference SHA-256, model id and file hash, settings,
tinto version and git commit, normalization version, hardware, UTC timestamps, fit result, metrics
and the output. Because runs embed transcripts, `tools/bench/results/` is git-ignored.

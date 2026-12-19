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

* Runners today: `fake` (echoes the reference), `fake-diarize` (echoes reference turns, where the
  reference is lines `start end speaker`) and `whisper` (below). Real runners implement
  `tinto::bench::Runner` (`include/bench/runner.hpp`).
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

## Transcription runner: `whisper` (T14)

`bench-run whisper <wav> <reference> --model-file <ggml.bin>` drives the product's own transcriber
(`MakeWhisperTranscriber`, whisper.cpp, language `es`, greedy sampling, all hardware threads).
It exists only when configured with `-DTINTO_WITH_WHISPER=ON`; with it OFF, `bench-run whisper`
exits 1 with a message and the rest of the harness builds as before.

* Model id is derived from the file name (`ggml-small-q5_1.bin` -> `whisper.cpp/ggml-small-q5_1`);
  `--model-id` overrides it.
* **Weights check (D12):** when a `MANIFEST.json` sits within three directories above the model
  file (as in `~/tinto-weights`), the file's SHA-256 is compared with it. The result is recorded in
  the run settings as `weights_manifest` (`verified`, `not-in-manifest`, `no-manifest`); a
  mismatch refuses to run (exit 1).
* **Accelerator:** the product factory uses the GPU whenever the linked whisper.cpp was built with
  one, so the run records `accel_used` (`gpu` or `cpu`) in its settings. The default build is
  CPU-only.
* **Fit gate, before loading:** the weights must fit within 80% of the free memory of the device
  that holds them (free RAM on CPU, free VRAM on a GPU build). Otherwise the run is recorded as
  `does-not-fit` (exit 2) without loading anything, so a model such as large-v3 f16 on a 4 GB GPU
  never crashes the process. There is no automatic CPU fallback on a GPU build: the product has none,
  and the benchmark measures what the product would do. The usual after-the-run gate (peak RAM and
  VRAM) still applies on top of this.
* An empty transcript of audio longer than 5 s is recorded as `error` (the product factory returns
  empty text when the model fails to load).

## Candidates (`candidates.tsv`)

Tab-separated catalog of every candidate with its eligibility under D10/Q9: `eligible` models run
through whisper.cpp (ggml) or sherpa-onnx; `not-eligible` ones (Parakeet, Canary, Qwen3-ASR,
Granite, Cohere) are listed with the reason and never run. Parsed by `ParseCatalog`
(`include/bench/catalog.hpp`); malformed lines are rejected with their line number.

## Smoke script

```sh
BENCH_RUN=build/tools/bench/bench-run tools/bench/scripts/smoke.sh audio.wav reference.txt [candidate-id ...]
```

Cuts a 60 s excerpt (`SMOKE_START`, `SMOKE_SECONDS`; needs `ffmpeg`) into a scratch directory
outside the repository, removed on exit, and runs every eligible transcription candidate whose
weights exist under `$TINTO_WEIGHTS` (default `~/tinto-weights`). Results go to `tools/bench/results/`
(git-ignored). The reference excerpt is the proportional slice of the reference words, so the WER of
an excerpt is only an approximate smoke signal. Never commit audio, references or results.

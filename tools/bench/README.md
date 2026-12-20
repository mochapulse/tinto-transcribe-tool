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
  reference is lines `start end speaker`), `whisper` (T14, below) and `sherpa` (diarization, T15,
  below). Real runners implement `tinto::bench::Runner` (`include/bench/runner.hpp`).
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

## Diarization runners (T15)

Build with `-DTINTO_WITH_DIARIZATION=ON` to get the `sherpa` runner; without it `bench-run` still builds and
`sherpa` reports that it is unavailable.

```sh
bench-run sherpa audio.wav reference-turns.txt \
  --segmentation ~/tinto-weights/sherpa-onnx-pyannote-segmentation-3-0/model.int8.onnx \
  --embedding ~/tinto-weights/sherpa-onnx-baseline/nemo_en_titanet_small.onnx [--threads 4] [--speakers 0]
```

* The runner calls the product's `tinto::AnalyzeSpeakers` (same code as `tinto analyze`). The two model files are
  linked into a scratch folder under the names the product expects. `--speakers 0` (default) is automatic counting.
* The reference is `start end speaker` lines; pass `-` when none exists. Then the run records turns and
  `hypothesis_speakers` but no DER. `speaker_count_error` and DER appear only with a reference.
* The run file records the SHA-256 of the segmentation model (`inputs.model.file_sha256`) and of both model files
  (`settings.segmentation_sha256`, `settings.embedding_sha256`), D12. Speaker labels are `S<cluster>`.
* `AnalyzeSpeakers` initializes the models on every call, so model init is inside `wall_sec` (and RTF);
  `load_sec` only covers staging the files.
* `candidates/diarization.tsv` lists every diarization candidate with its eligibility (D10, Q9): only the sherpa
  baseline is `eligible`; pyannote community-1, DiariZen and Sortformer v1/v2.1 are `not-eligible` (no confirmed
  ONNX export; nothing is downloaded). It is parsed by `ParseDiarizeCandidates` and checked by `bench-diarize`.
* `scripts/smoke-diarize.sh <bench-run> <wav> <seg.onnx> <emb.onnx> [start-sec]` cuts 60 s (ffmpeg) into a
  scratch folder outside the repository, runs the runner and prints only measurements and the speaker count.
* Test `bench-diarize` uses a deterministic two-tone control (220 Hz / 440 Hz, known turns). Tones are not speech,
  so the sherpa model returns no turns on them: the control proves DER plumbing (exact echo 0, a 1 s boundary
  error 0.1), the fit gate and `-` references, not separation quality. Set `-DTINTO_BENCH_SEGMENTATION_MODEL=...
  -DTINTO_BENCH_EMBEDDING_MODEL=...` to also run the real runner inside that test.

## Full runs and the report (T16)

Tags: `bench-run ... --tag KEY=VALUE` (repeatable) is stored in the run's settings as `tag.KEY`. The driver
uses `tier` (`A` private real recording, `B` Spanish talks with English terms, `C` noisy controls, `D`
accent controls), `condition` (for example `clean-pr`, `snr10-pr`, `real`) and `reference_kind`
(`silver` = approximate, `public` = a corpus reference). A model whose weights cannot fit is detected from
the file size before the file is hashed.

```sh
# 1. Inputs (scratch outside the repository; never committed). Tier A needs the private recording.
tools/bench/scripts/prepare-tiers.sh "$SCRATCH/tiers" --real-wav REAL.wav --real-ref REAL.txt
tools/bench/scripts/prepare-tier-b.sh ~/tinto-bench-data/mtedx-es/extracted "$SCRATCH/tiers"   # when mTEDx is complete
# 2. Sequential, resumable runs (RTF is measured: keep the machine otherwise idle).
BENCH_RUN=build/tools/bench/bench-run tools/bench/scripts/run-all.sh "$SCRATCH/tiers" "$SCRATCH/results"
# 3. Tables and picks.
build/tools/bench/bench-report --results-dir "$SCRATCH/results" --catalog tools/bench/candidates.tsv \
  --diarize-catalog tools/bench/candidates/diarization.tsv
```

* `run-all.sh` runs every eligible whisper candidate whose weights exist (ascending file size) over every item
  in the tiers directory, plus the sherpa diarization baseline on items tagged `diarize=yes`. Runs already
  recorded are skipped, so an interrupted run resumes with the same command; tier A items are repeated
  `REPEATS` times (default 3) and the other items run once; a `does-not-fit` model is not retried on that item.
  `--dry-run`, `--only-tier T` and `--only-model ID` narrow or preview the plan.
* Tier D: a deterministic subset of one OpenSLR set (ids sorted, every `STRIDE`-th utterance until about
  `SET_SECONDS` of audio), concatenated, with the `line_index` texts as reference. Tier C: the first tier D set mixed
  with DEMAND (PCAFETER ch01) noise at 20, 10, 5 and 0 dB SNR with seed 42 (`tools/data/noise_mix`).
  Tier B (`prepare-tier-b.sh`): the talks that `select_lang` keeps, as excerpts of their first `EXCERPT_SECONDS`
  (`TALKS` of them; `SELECT_ARGS="--hours-budget H"` ranks the pool by English-term share first). It prints the English-term
  share of the excerpts actually used and checks each excerpt's length against its last reference timestamp.
* **Variants and reruns.** `bench-run whisper ... --split-sec N` (5-30) decodes consecutive chunks cut at the quietest
  200 ms of the last 40% of each chunk (`src/split.cpp`, no model, deterministic) instead of one long stream; the run
  records `chunking=pause-split-Ns` and `tag.variant=split`. Whole-recording decoding (the product's behaviour) stays
  the default and the `whole` variant. `run-all.sh` takes `VARIANT=split` (and `SPLIT_SEC`) and `RERUN=label`
  (new whisper runs tagged `rerun=label`, counted separately, so a repeat on an idle machine is recorded next to the
  old ones). Both skip diarization. Reason for the split variant: on long stitched input the greedy decoder can fall
  into a repetition loop, which scores a WER above 100% and says nothing about model quality.
* **Tier B as measured (read this before trusting a pick).** The first tier B is 6 mTEDx excerpts of at most 200 s
  (1027 s, 1491 reference words), the first 6 talks of an English-share-ranked pool of 1 h, taken in alphabetical order,
  not hand-picked. Their measured English-term share is **2.28%** overall (per talk 3.0, 3.9, 4.2, 0.3, 0 and 1.8%), below
  the 5-15% target of D7: no selection of mTEDx talks reaches it (0.14% over all talks, 4.5% at most per talk), so the maintainer accepted
  tier B as it is on 2026-12-19 (D7 closed; Bangor Miami is not downloaded). Tier B is labelled with its real share. Tier B is small and its references are
  subtitles with untranscribed stretches (1.45 words per second), so a selection made on it is weak evidence.
* The `split` variant is an approximate **energy-based pause split** (20 s chunks by default, cut at the quietest 200 ms of
  the last 40% of each chunk), not a voice-activity detector. It bounds a repetition loop to one chunk; it does not
  reproduce the product's VAD gate.
* `bench-report` and `bench-table generate` take `--variant whole|split` (default `whole`) and apply the **rerun rule**:
  when a (task, tier, condition, model, variant) cell has runs tagged `rerun`, only those count in the tables, the picks
  and the exported table; the older runs stay on disk and are listed as superseded in the report (never deleted, D12).
* **Exclusions (early elimination).** `bench-report` and `bench-table generate` take `--exclude-model ID=reason`
  (repeatable; the reason is required). An excluded model leaves the pick and the exported candidates; the report lists it
  under "Excluded models" with the reason, the non-silver tiers it was measured on and its pooled WER there (its rows stay in
  the tier tables, marked `(excluded)`), and the table records the same in `excluded_models`. Nothing else changes: a model
  that is not listed and lacks a condition another model has is still `incomplete` and never picked.
  For the first tier B (maintainer, 2026-12-19) `ggml-large-v3` and `ggml-large-v3-q5_0` are excluded from tier B and from
  every split run because they are dominated on the whole-recording tiers already run (A, C, D): pooled WER about 70-78%
  against about 3% for the best, and the slowest RTF (1.2-1.6). The split variant is measured on tier B only (no split
  runs on tiers C and D), so the selection rests on tier B (whole and split reported separately) with tier C whole as
  secondary evidence.
* `bench-report` reads the immutable records of one machine and prints Markdown: one table per task and tier
  (WER, English-term error where the reference has such terms, median RTF over the repeats, peak RAM and VRAM,
  load time, size, status including `does-not-fit`), then the selection.
* Selection (Q6, D9): one pick per stage. The pick is decided on tiers B and C when tier B exists, otherwise on D
  and C and labelled `provisional`. Each deciding tier counts equally (mean of its conditions); tiers are never
  pooled into one pile of utterances, and a tier with a silver reference (tier A) is refused as a deciding tier.
  A model missing a condition that another model has is `incomplete` and not picked. Diarization has one eligible
  candidate and no turn reference, so its pick rests on fit and speed alone and the report says so.

### Traceability, agreement and the run log

`bench-report` also prints, after the tables and the selection:

* **Cross-model agreement** (tier A): cell (row X, column Y) is the WER of model X using model Y's transcript as the
  reference, computed offline from the recorded transcripts (no extra runs), plus each model against the silver
  reference when `--silver-reference FILE` hashes to the recorded `reference_sha256`. It is agreement, not accuracy.
* **Run log**: every recorded run in chronological order, failures and `does-not-fit` included; `--run-log FILE` adds
  attempts that produced no record (lines with `FAILED`).
* **Run index**: every run with its run ID, audio SHA-256, model file SHA-256, settings hash, tinto commit and start
  time (12-character prefixes, no transcript text). Each table row also lists the run IDs behind it.

`run-all.sh` appends every attempt to `RESULTS_DIR/run-log.txt`; the results directory and its log stay git-ignored.

## Distributable table: `bench-table` (T20)

`bench-table generate` turns the immutable run records of the reference machine into
`bench-table.json`, the file `tinto init` reads (format: [`docs/bench-table.md`](../../docs/bench-table.md);
the committed result is [`data/bench-table.json`](../../data/bench-table.json): numbers, ids and hashes only).
`bench-table validate FILE [--werror]` checks any table against the schema the product parses
(`ParseBenchTable`) plus gaps a successful parse does not show.

```sh
tools/bench/scripts/make-calibration-clip.sh ~/tinto-bench-data/openslr-latam-slr61/es_ar_female.zip clip.wav 30
build/tools/bench/bench-table generate --results-dir RESULTS --reference-machine m-xxxxxxxxxxxx \
  --catalog tools/bench/candidates.tsv --diarize-catalog tools/bench/candidates/diarization.tsv \
  --weights-manifest ~/tinto-weights/MANIFEST.json --clip-file clip.wav \
  --clip-id openslr-slr61-es-ar-female-30s --clip-corpus openslr-latam-slr61 \
  --licences-tsv tools/data/licences.tsv --out data/bench-table.json
build/tools/bench/bench-table validate data/bench-table.json
```

How each field is derived (`src/table.cpp`):

* **WER and reference RTF** are the pooled values of `PoolForSelection` (the same numbers as the
  report's selection table) over the deciding tiers of the reference machine: B and C, or D and C
  when tier B does not exist. The silver tier A never enters the WER. A model that lacks a
  deciding condition, did not fit or failed is omitted with a warning.
* **Peak RAM / VRAM** are the maximum over every ok run of the model on the reference machine (tier A
  included), rounded up to whole MB, because they are a fit gate and not a quality number.
* **File size, sha256, licence** come from the weights manifest; the generator refuses to run when a
  run record names a different file hash or size than the manifest (D12).
* **Model version, quantization, variant** come from the ggml file name (`ggml-large-v3-turbo-q5_0` ->
  `large-v3-turbo`, `q5_0`; no suffix means `f16`). **Engine version** is the whisper.cpp revision pinned
  in the top-level `CMakeLists.txt` (`--engine-version` overrides it).
* **Device** is the accelerator the runs used (`cpu` or `gpu`). With runs for both devices, the
  generator aggregates them independently and emits schema v2, preserving each logical model ID
  with one entry per device. Both views need compatible deciding tiers and a probe measurement.
  `--device` keeps one device and emits schema v1; single-device input also remains v1.
* **Probe** (`ggml-base-q5_1`): its pooled RTF on every machine under `--results-dir`, one entry per
  machine, plus the calibration clip's id, sha256, size and licence. The licence is read from
  `tools/data/licences.tsv` (`--clip-corpus`, status must be `verified`) or given with `--clip-license`.
* **Not eligible** catalog entries are listed with their reason, never given numbers.
* **Diarization**: the only eligible candidate has no DER reference on the deciding tiers (tier A is
  silver), so it is omitted with a warning rather than given an invented error rate; the built-in
  diarization default applies until a DER measurement exists.
* **Provisional**: the table records `provisional`, `deciding_tiers` and `deciding_label` (extra keys the
  parser ignores). Tiers D+C make it provisional; it is final only when tier B exists.
* **Determinism**: the table holds no clock of its own. `generated` is the newest run start time,
  `tinto_version` is the one recorded by that run, candidates are sorted by id and keys are in a fixed
  order, so the same records and inputs give a byte-identical file (pinned by `bench-table-gen`).

The calibration clip is audio and is never committed. `make-calibration-clip.sh` rebuilds it
byte-identically (no dither) from the first utterances of an OpenSLR archive. TODO: the table has no
`probe.clip_url` yet because OpenSLR hosts archives, not single clips; until the clip is hosted
somewhere with a stable URL, `tinto calibrate` needs `--clip` and `validate` warns about it.

Tests: `ctest -R bench-table-gen` runs the generator on hand-built records (fields, silver exclusion,
determinism, refusals, validator), checks the committed real table against the schema and runs
`Lookup` on four synthetic machines.

CUDA candidates require timestamped GPU utilization evidence on every deciding run. A model is
excluded for that device if any run reaches 98% utilization for ten consecutive seconds; missing,
invalid, sparse, or insufficiently covering samples make it indeterminate and also exclude it.
The sampler is device-wide, so other GPU processes can affect the measurement. Samples must be no
more than 1.5 seconds apart and cover the measured load and inference time within 1.5 seconds.
CPU candidates are unaffected. The probe measures speed only and is not a GPU model candidate;
when the GPU probe is unavailable, mixed-device generation retains the CPU table and warns.

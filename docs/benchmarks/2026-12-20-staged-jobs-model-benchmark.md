# Model benchmark: final results on this PC (staged jobs, T16/T18)

Status: **final for this plan, under the limits below** (6 tier B excerpts, one run each, greedy decoder with no temperature
fallback, no DER reference, no CUDA or microphone test, no `clip_url`); it is not release-quality evidence. Tier B (mTEDx, Spanish talks with English terms) was run on every model that stayed in the
selection, so the pick is decided on tiers B and C, whole-recording variant (the product's behaviour). A second variant
(pause-split decoding, tier B only) is reported in
[`2026-12-20-staged-jobs-model-benchmark-split.md`](2026-12-20-staged-jobs-model-benchmark-split.md) and gives the same pick.
Plan: `odd/pipeline/staged-jobs/` (T16, T18, T19, T20, D6-D12, Q6). Run dates: 2026-12-19 and 2026-12-20 (UTC).
This file holds numbers and identifiers only: no audio, no transcript text and no reference text. The immutable run records
stay out of git (`tools/bench/results/` and the scratch directories named in "Resume and extension commands").

## Result

| Stage | Pick | Rule | Evidence |
|---|---|---|---|
| Transcription | `whisper.cpp/ggml-medium-q5_0` | `best-quality`: best pooled WER; the others are not within 5% relative of it, so speed never had to break a tie | tiers B+C pooled WER 5.00% (tier B 7.09%, tier C 2.90%), RTF 0.529, peak RAM 1270 MB, 514 MB on disk (CPU) |
| Transcription, split variant | `whisper.cpp/ggml-medium-q5_0` | `best-quality` | tier B only: WER 7.88%, RTF 0.982; turbo f16 and turbo-q8_0 follow at 8.88% |
| Diarization | `sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small` | `only-fitting-candidate` | one eligible candidate (D10, Q9); no speaker-turn reference exists, so DER was **not** measured: fit and speed only (RTF 0.068, peak RAM 410 MB) |

Definitions. **Pooled** WER is the mean of the per-tier means: each deciding tier counts equally, whatever its number of words
(tiers are not pooled into one pile of utterances). A word-weighted tier B would give 7.55% instead of 7.09% for medium and does not
change any pick. **Peak RAM** 1270 MB for `medium-q5_0` is the maximum over all tiers measured, including the silver tier A; the
maximum over the deciding tiers B+C alone is 1208 MB. The table's `peak_ram_mb` keeps the all-tier maximum (conservative for the
fit gate). **Tier A** was measured on private audio that was deleted at T18: the tier A inputs in the scratch tiers directory are
now dangling symlinks, and only the immutable run records remain, so tier A results cannot be re-run or re-scored.

Runners-up on the whole variant (tiers B+C pooled): `small-q5_1` 10.26% (RTF 0.166), `turbo-q5_0` 18.23%, `turbo` f16 26.12%,
`base-q5_1` 28.53%, `turbo-q8_0` 28.78%. On tier B alone medium is also the best (7.09%), then `turbo` f16 (8.86%). The turbo f16 and q8_0 variants fail on tier C (43-45% WER), where the greedy decoder repeats text; see the limits.

**Excluded models (reasoned exclusions, maintainer decision 2026-12-19).** `whisper.cpp/ggml-large-v3` (f16) and
`whisper.cpp/ggml-large-v3-q5_0` were eliminated early. On the whole-recording tiers already run (A, C, D) they were dominated:
pooled WER 70.37% and 77.51% on tiers C+D against about 3% for the best model there, and the slowest RTF (1.2-1.6). They were
therefore not run on tier B and not in the split variant. The high pooled WER does **not** come from a measured quality ranking:
it comes from greedy-decoder repetition loops on single clips (for example `large-v3` 202.8%, 115.1% and 67.2% on tier C
conditions against 26.1% on clean audio; `large-v3-q5_0` 173.1% on one clip) under the product's decoder setup, which has no
temperature fallback. The maintainer decision to exclude them stands, and the picks are conditional on that decoder setup. The bench tools record this with `--exclude-model ID=reason`; the
rows stay in the tier tables marked `(excluded)` and are listed under "Excluded models" below. The excluded models never enter a pick.

## Machine and engine

- Reference machine for the numbers: `m-e5f9762bbc0c`, 12th Gen Intel Core i5-12450H, 12 threads, 7 GB RAM (WSL2), RTX 3050
  Laptop GPU with 4 GB VRAM reported by `nvidia-smi` (the record stores no GPU name, so the generated machine section below
  says "name not detected"). Second machine, native Windows 11 (`m-67e61ab47c7c`, same CPU and GPU, 15 GB RAM): tiers D and C
  only (26 runs). It is not in this report's tables; it contributes the probe RTF of `data/bench-table.json`, whose pick it does not change.
- **CPU-only build on both machines.** whisper.cpp was built without CUDA, so every run used the CPU (`accel_used = cpu`);
  the GPU was never loaded. The VRAM column is sampling noise (0 to a few tens of MB). RTF and RAM here do not transfer to a
  GPU build, and **no CUDA run exists**.
- Engine: the product's own transcriber (`MakeWhisperTranscriber`, language `es`, greedy sampling, 12 threads) and the product's
  `AnalyzeSpeakers` for diarization. Weights are checked against `~/tinto-weights/MANIFEST.json` (sha256, pinned revisions).
- The overnight tier B run (about 1.7 h) was done with the machine otherwise idle. Tier C and D runs from 2026-12-19 ran while the
  mTEDx download used disk and network, and short low-priority builds ran during two models; their RTFs may carry a little noise.

## Method

- Runner: `bench-run` (`tools/bench/README.md`), driven by `tools/bench/scripts/run-all.sh`, sequential and resumable. Candidates:
  every eligible Whisper variant whose weights exist (base-q5_1, small-q5_1, medium-q5_0, large-v3 f16 and q5_0, large-v3-turbo
  f16, q5_0 and q8_0) plus the sherpa-onnx diarization baseline. Models that are not ggml or ONNX are listed at the end as
  not-eligible (D10, Q9). No candidate failed the fit gate on this machine.
- Scoring: WER with the fixed `norm-v1` normalization (case and accents folded, `ñ` kept, numerals not converted); RTF excludes
  model load; peak RAM is the sampled process resident set. Tier A items ran 3 times (median RTF shown); tiers B, C and D ran once
  per model and variant, so single-run noise is not averaged out.
- **Tier A** (silver, D8): one private real recording, 552.74 s, with an approximate reference taken as is. Its WER is agreement
  with a strong external model, not ground truth, and it never decides a pick or mixes with other tiers. **The recording and
  its transcript were deleted from the repository checkout at T18** (2026-12-20); only the immutable run records (numbers and
  hashes, kept outside git with a backup) remain, so tier A cannot be re-run or re-scored. It was measured on private audio and
  no excerpt of it is published here.
- **Tier B** (public reference): 6 mTEDx Spanish excerpts of at most 200 s (1027 s, 1491 reference words), the first 6 talks of an
  English-share-ranked pool of 1 h, in alphabetical order, not hand-picked. Source: mTEDx (CC BY-NC-ND 4.0, local scoring only, never
  redistributed). Run whole (the product's behaviour) here and pause-split in the companion report.
- **Tier D** (accent controls): deterministic subsets of OpenSLR SLR74 (Puerto Rican, female) and SLR71 (Chilean, female), CC BY-SA 4.0;
  ids sorted, every 4th taken until about 300 s, concatenated, with the corpus `line_index` text as reference (53 and 60 utterances).
- **Tier C** (noisy controls): the Puerto Rican set mixed with DEMAND cafeteria noise (PCAFETER, channel 1) at 20, 10, 5 and 0 dB SNR,
  seed 42 (`tools/data/noise_mix`).
- **Selection** (Q6, D9): among models that fit, best WER; then the fastest among those within 5% relative WER of the best; ties go to
  the smaller model; no RTF gate. Computed on the deciding tiers only (B and C): each tier counts equally (mean of its conditions),
  tiers are not pooled into one pile of utterances, and a silver tier is refused. A model that lacks a condition another has is
  `incomplete` and never picked.
- Sources and licences: mTEDx, OpenSLR SLR71 and SLR74, DEMAND (zenodo 1227121), see `tools/data/licences.tsv` and
  `docs/benchmarks/audio-sources.md`. Weights: Whisper (MIT) ggml conversions from the local `~/tinto-weights` store.

## Reading the results (limits)

1. **English-term share of tier B is only 2.28%** (per talk 3.0, 3.9, 4.2, 0.3, 0 and 1.8%), below the 5-15% target of D7: no
   selection of mTEDx talks reaches it (0.14% over all talks, 4.5% at most per talk). The maintainer accepted tier B as it is on
   2026-12-19 (D7 closed; Bangor Miami is not downloaded). The benchmark therefore says little about code-switching. In addition, the
   benchmark's own English lexicon (`IsEnglishTerm`) finds none of those terms in the tier B references, so the **English-term error
   rate is not reported on tier B** (shown as `-`); only tier A (private, silver) had lexicon terms. Do not read the pick as proven
   good on English terms.
2. **Tier B is small and its references are subtitles** with untranscribed stretches (1.45 words per second): 6 excerpts, one run
   each. A selection made on it is weak evidence, so tier C (whole) stays in the pool as secondary evidence. Per talk, `turbo` f16 beats `medium-q5_0` on 2 of the 6 talks and loses on the other 4 (`turbo-q5_0` scores 28.87% against 6.19% for medium on one of them),
   but one run per condition cannot separate luck from quality.
3. **Decoder failures affect the numbers.** Several rows score a WER above 100% or a doubled WER (for example `base-q5_1` 123.87% on one tier B
   talk, turbo f16 and q8_0 at 43-45% pooled on tier C) because the greedy decoder with no temperature fallback fell into a repetition loop.
   The product decodes whole recordings the same way, so this is the product's behaviour, but it is a property of the decoding setup,
   not only of model quality. The split variant (companion report) bounds a loop to one chunk and gives the same pick.
4. **Not measured.** Diarization error (DER) has no reference on any tier (tier A has no speaker turns), so the diarization pick rests on
   fit and speed alone and the baseline over-clusters (37 speakers found on the 552 s recording). No CUDA or GPU run exists on either
   machine. No microphone capture was benchmarked: all inputs are files.
5. **Calibration clip hosting.** `data/bench-table.json` has no `probe.clip_url`: the 30 s calibration clip (OpenSLR SLR61 excerpt,
   CC-BY-SA-4.0) is not hosted anywhere with a stable URL, so `tinto calibrate` needs `--clip` until it is. The clip is audio and is not committed.
6. **The exclusion of `large-v3` and `large-v3-q5_0` rests on decoder loops, not on quality.** Their pooled WER (70.37% and
   77.51% on tiers C+D) comes from repetition loops of the greedy decoder without temperature fallback on single clips; it is not a
   measured quality ranking. The maintainer decision stands, and the picks are conditional on this decoder setup (a decoder with
   temperature fallback could change the order).
7. One machine class (i5-12450H, CPU only); a second machine (Windows) covers tiers D and C only for the probe RTF.

The tables below are the unedited output of `bench-report` (commands at the end). Their headings are the tool's own.

---

### Machine

- CPU: 12th Gen Intel(R) Core(TM) i5-12450H (12 threads), RAM 7 GB
- GPU: present, name not detected, VRAM 4096 MB; accelerator detected by tinto init: cuda
- Accelerator actually used by the benchmark runs: cpu
- The GPU was detected but not used: the engine in these runs is a CPU-only build, so the VRAM column is not a GPU measurement.

## Transcription results

### Tier A (silver reference, WER is approximate)

| Model | Condition | Runs | Status | WER | English-term error | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | real | 3 | ok | 49.57% | 0.00% | 0.126 | 342 | 0 | 0.12 | 57 | 20261219T040549Z-aadeb04e, 20261219T040700Z-975a58e9, 20261219T040743Z-b770f141 |
| whisper.cpp/ggml-large-v3 (excluded) | real | 3 | ok | 34.42% | 0.00% | 1.642 | 4065 | 0 | 2.36 | 2952 | 20261219T084700Z-ee527d4a, 20261219T090222Z-2827a3ef, 20261219T091741Z-65147b86 |
| whisper.cpp/ggml-large-v3-q5_0 (excluded) | real | 3 | ok | 39.97% | 0.00% | 1.209 | 2146 | 0 | 0.72 | 1031 | 20261219T064244Z-7e160b9e, 20261219T065356Z-f33c9721, 20261219T070512Z-bd2b3dc5 |
| whisper.cpp/ggml-large-v3-turbo | real | 3 | ok | 31.77% | 0.00% | 0.934 | 1963 | 0 | 0.90 | 1549 | 20261219T074929Z-e9c3ac28, 20261219T075810Z-a792a6cb, 20261219T080655Z-f4a7a22c |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | real | 3 | ok | 28.76% | 0.00% | 0.930 | 961 | 0 | 0.35 | 547 | 20261219T050947Z-03e0af89, 20261219T051824Z-4cc76dbb, 20261219T052702Z-6489e04b |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | real | 3 | ok | 32.02% | 20.00% | 0.633 | 1247 | 0 | 0.53 | 834 | 20261219T060034Z-f57c5801, 20261219T060627Z-c16f0796, 20261219T061222Z-9fbce790 |
| whisper.cpp/ggml-medium-q5_0 | real | 3 | ok | 32.42% | 0.00% | 0.609 | 1269 | 0 | 0.43 | 514 | 20261219T043619Z-b253a046, 20261219T044117Z-8766e96e, 20261219T044657Z-3a68e142 |
| whisper.cpp/ggml-small-q5_1 | real | 3 | ok | 37.77% | 0.00% | 0.322 | 610 | 0 | 0.19 | 181 | 20261219T041103Z-78634aa8, 20261219T041402Z-1d1e99e6, 20261219T041749Z-9dcd5119 |

### Tier B (public reference)

| Model | Condition | Runs | Status | WER | English-term error | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | talk-Bk_ee1E7Vfg | 1 | ok | 20.20% | - | 0.067 | 271 | 151 | 0.15 | 57 | 20261219T170402Z-163fc4f5 |
| whisper.cpp/ggml-large-v3-turbo | talk-Bk_ee1E7Vfg | 1 | ok | 3.24% | - | 0.995 | 1860 | 0 | 1.32 | 1549 | 20261220T052623Z-2c0013e2 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-Bk_ee1E7Vfg | 1 | ok | 3.99% | - | 1.227 | 858 | 0 | 0.32 | 547 | 20261220T045445Z-aebdd6a3 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-Bk_ee1E7Vfg | 1 | ok | 3.74% | - | 0.794 | 1144 | 0 | 0.75 | 834 | 20261220T051143Z-a3f34584 |
| whisper.cpp/ggml-medium-q5_0 | talk-Bk_ee1E7Vfg | 1 | ok | 4.49% | - | 0.561 | 945 | 47 | 0.90 | 514 | 20261219T170954Z-367eaca4 |
| whisper.cpp/ggml-small-q5_1 | talk-Bk_ee1E7Vfg | 1 | ok | 6.48% | - | 0.185 | 466 | 114 | 0.22 | 181 | 20261219T170527Z-a9fb19b5 |
| whisper.cpp/ggml-base-q5_1 | talk-KMyOdy1DtKQ | 1 | ok | 123.87% | - | 0.042 | 309 | 0 | 0.13 | 57 | 20261219T170418Z-6f22328f |
| whisper.cpp/ggml-large-v3-turbo | talk-KMyOdy1DtKQ | 1 | ok | 12.90% | - | 0.809 | 1918 | 0 | 1.09 | 1549 | 20261220T053049Z-63723c5e |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-KMyOdy1DtKQ | 1 | ok | 19.35% | - | 0.905 | 914 | 0 | 0.33 | 547 | 20261220T045919Z-8da046f1 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-KMyOdy1DtKQ | 1 | ok | 23.87% | - | 0.782 | 1207 | 0 | 0.46 | 834 | 20261220T051531Z-a376566f |
| whisper.cpp/ggml-medium-q5_0 | talk-KMyOdy1DtKQ | 1 | ok | 10.32% | - | 0.487 | 944 | 25 | 0.38 | 514 | 20261219T171230Z-ffed0139 |
| whisper.cpp/ggml-small-q5_1 | talk-KMyOdy1DtKQ | 1 | ok | 13.55% | - | 0.157 | 576 | 0 | 0.21 | 181 | 20261219T170618Z-5882aafd |
| whisper.cpp/ggml-base-q5_1 | talk-QLZ71ArOIjo | 1 | ok | 22.93% | - | 0.054 | 271 | 7 | 0.17 | 57 | 20261219T170430Z-50358bfc |
| whisper.cpp/ggml-large-v3-turbo | talk-QLZ71ArOIjo | 1 | ok | 12.03% | - | 0.988 | 1923 | 0 | 1.11 | 1549 | 20261220T053406Z-eb39b10b |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-QLZ71ArOIjo | 1 | ok | 14.66% | - | 0.972 | 921 | 0 | 0.37 | 547 | 20261220T050229Z-7593e594 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-QLZ71ArOIjo | 1 | ok | 20.30% | - | 0.790 | 1144 | 0 | 0.48 | 834 | 20261220T051807Z-99633bd0 |
| whisper.cpp/ggml-medium-q5_0 | talk-QLZ71ArOIjo | 1 | ok | 13.53% | - | 0.502 | 944 | 0 | 0.40 | 514 | 20261219T171409Z-f7da837b |
| whisper.cpp/ggml-small-q5_1 | talk-QLZ71ArOIjo | 1 | ok | 15.04% | - | 0.183 | 465 | 14 | 0.19 | 181 | 20261219T170654Z-15739e65 |
| whisper.cpp/ggml-base-q5_1 | talk-StB-qZ6lLLE | 1 | ok | 14.13% | - | 0.061 | 267 | 15 | 0.13 | 57 | 20261219T170440Z-bf33c217 |
| whisper.cpp/ggml-large-v3-turbo | talk-StB-qZ6lLLE | 1 | ok | 8.03% | - | 0.956 | 1855 | 0 | 1.07 | 1549 | 20261220T053643Z-811587ee |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-StB-qZ6lLLE | 1 | ok | 7.48% | - | 0.957 | 854 | 0 | 0.35 | 547 | 20261220T050501Z-ebce824f |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-StB-qZ6lLLE | 1 | ok | 8.03% | - | 0.737 | 1140 | 0 | 0.49 | 834 | 20261220T052005Z-8aa1923b |
| whisper.cpp/ggml-medium-q5_0 | talk-StB-qZ6lLLE | 1 | ok | 6.65% | - | 0.868 | 941 | 0 | 0.47 | 514 | 20261220T044827Z-fb8a782e |
| whisper.cpp/ggml-small-q5_1 | talk-StB-qZ6lLLE | 1 | ok | 7.76% | - | 0.190 | 462 | 5 | 0.19 | 181 | 20261219T170725Z-27b4aa71 |
| whisper.cpp/ggml-base-q5_1 | talk-XWxEXq1Vlp8 | 1 | ok | 52.58% | - | 0.042 | 270 | 60 | 0.16 | 57 | 20261219T170449Z-73e390d8 |
| whisper.cpp/ggml-large-v3-turbo | talk-XWxEXq1Vlp8 | 1 | ok | 12.37% | - | 1.378 | 1894 | 0 | 0.84 | 1549 | 20261220T054104Z-b675850d |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-XWxEXq1Vlp8 | 1 | ok | 28.87% | - | 1.278 | 921 | 0 | 0.34 | 547 | 20261220T050900Z-fdbe6324 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-XWxEXq1Vlp8 | 1 | ok | 13.40% | - | 0.904 | 1177 | 0 | 0.48 | 834 | 20261220T052257Z-ac462790 |
| whisper.cpp/ggml-medium-q5_0 | talk-XWxEXq1Vlp8 | 1 | ok | 6.19% | - | 0.686 | 1208 | 0 | 0.40 | 514 | 20261220T045037Z-c24bc6aa |
| whisper.cpp/ggml-small-q5_1 | talk-XWxEXq1Vlp8 | 1 | ok | 34.02% | - | 0.172 | 542 | 71 | 0.21 | 181 | 20261219T170759Z-59604551 |
| whisper.cpp/ggml-base-q5_1 | talk-fwbdRtVelzY | 1 | ok | 3.69% | - | 0.056 | 263 | 68 | 0.17 | 57 | 20261219T170409Z-eb0aaf1f |
| whisper.cpp/ggml-large-v3-turbo | talk-fwbdRtVelzY | 1 | ok | 4.61% | - | 0.860 | 1850 | 0 | 0.99 | 1549 | 20261220T052806Z-e75bb2c8 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-fwbdRtVelzY | 1 | ok | 5.07% | - | 0.854 | 848 | 0 | 0.34 | 547 | 20261220T045623Z-44712f1b |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-fwbdRtVelzY | 1 | ok | 4.61% | - | 0.636 | 1135 | 0 | 0.46 | 834 | 20261220T051257Z-610e128f |
| whisper.cpp/ggml-medium-q5_0 | talk-fwbdRtVelzY | 1 | ok | 1.38% | - | 0.507 | 937 | 50 | 1.39 | 514 | 20261219T171054Z-08228195 |
| whisper.cpp/ggml-small-q5_1 | talk-fwbdRtVelzY | 1 | ok | 3.23% | - | 0.158 | 457 | 0 | 0.21 | 181 | 20261219T170546Z-758f0913 |

### Tier C (public reference)

| Model | Condition | Runs | Status | WER | English-term error | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | snr0-pr | 1 | ok | 24.75% | - | 0.048 | 281 | 0 | 0.12 | 57 | 20261219T040758Z-8a2b52d4 |
| whisper.cpp/ggml-large-v3 (excluded) | snr0-pr | 1 | ok | 202.75% | - | 1.136 | 3555 | 0 | 2.51 | 2952 | 20261219T092338Z-bf48fb9d |
| whisper.cpp/ggml-large-v3-q5_0 (excluded) | snr0-pr | 1 | ok | 31.24% | - | 1.364 | 2118 | 0 | 0.72 | 1031 | 20261219T071209Z-537816d4 |
| whisper.cpp/ggml-large-v3-turbo | snr0-pr | 1 | ok | 44.20% | - | 0.774 | 1871 | 0 | 0.85 | 1549 | 20261219T081056Z-914d8f9f |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | snr0-pr | 1 | ok | 3.54% | - | 0.910 | 869 | 0 | 0.37 | 547 | 20261219T053140Z-0e18ffe2 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | snr0-pr | 1 | ok | 91.55% | - | 0.619 | 1219 | 0 | 0.51 | 834 | 20261219T061533Z-f24dfb4b |
| whisper.cpp/ggml-medium-q5_0 | snr0-pr | 1 | ok | 5.50% | - | 0.481 | 954 | 0 | 0.64 | 514 | 20261219T044925Z-2cb619e8 |
| whisper.cpp/ggml-small-q5_1 | snr0-pr | 1 | ok | 10.61% | - | 0.163 | 475 | 0 | 0.35 | 181 | 20261219T165938Z-ec562552 |
| whisper.cpp/ggml-base-q5_1 | snr10-pr | 1 | ok | 15.32% | - | 0.046 | 281 | 0 | 0.12 | 57 | 20261219T040813Z-9863af34 |
| whisper.cpp/ggml-large-v3 (excluded) | snr10-pr | 1 | ok | 34.58% | - | 1.440 | 4036 | 0 | 2.80 | 2952 | 20261219T093107Z-aeb1ea87 |
| whisper.cpp/ggml-large-v3-q5_0 (excluded) | snr10-pr | 1 | ok | 94.89% | - | 1.189 | 2118 | 0 | 0.76 | 1031 | 20261219T071814Z-50d6a625 |
| whisper.cpp/ggml-large-v3-turbo | snr10-pr | 1 | ok | 43.22% | - | 0.773 | 1871 | 0 | 0.87 | 1549 | 20261219T081457Z-3ab3c2c4 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | snr10-pr | 1 | ok | 2.75% | - | 0.971 | 933 | 0 | 0.36 | 547 | 20261219T053637Z-f5273e39 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | snr10-pr | 1 | ok | 42.83% | - | 0.588 | 1156 | 0 | 0.52 | 834 | 20261219T061834Z-fc97795f |
| whisper.cpp/ggml-medium-q5_0 | snr10-pr | 1 | ok | 1.96% | - | 0.472 | 954 | 0 | 0.38 | 514 | 20261219T045150Z-0d9678cc |
| whisper.cpp/ggml-small-q5_1 | snr10-pr | 1 | ok | 6.09% | - | 0.158 | 475 | 0 | 0.23 | 181 | 20261219T170027Z-4938b94e |
| whisper.cpp/ggml-base-q5_1 | snr20-pr | 1 | ok | 12.97% | - | 0.046 | 281 | 0 | 0.12 | 57 | 20261219T040828Z-cf133092 |
| whisper.cpp/ggml-large-v3 (excluded) | snr20-pr | 1 | ok | 67.19% | - | 0.929 | 4038 | 0 | 2.51 | 2952 | 20261219T093602Z-dd199dd7 |
| whisper.cpp/ggml-large-v3-q5_0 (excluded) | snr20-pr | 1 | ok | 173.08% | - | 1.090 | 1634 | 0 | 0.94 | 1031 | 20261219T072348Z-2783b47c |
| whisper.cpp/ggml-large-v3-turbo | snr20-pr | 1 | ok | 42.63% | - | 0.769 | 1871 | 0 | 1.19 | 1549 | 20261219T081856Z-087d2026 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | snr20-pr | 1 | ok | 42.63% | - | 0.851 | 869 | 0 | 0.36 | 547 | 20261219T054057Z-599a3815 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | snr20-pr | 1 | ok | 43.81% | - | 0.613 | 1156 | 0 | 0.53 | 834 | 20261219T062144Z-7694c5c3 |
| whisper.cpp/ggml-medium-q5_0 | snr20-pr | 1 | ok | 1.77% | - | 0.437 | 954 | 0 | 0.38 | 514 | 20261219T045405Z-5418e609 |
| whisper.cpp/ggml-small-q5_1 | snr20-pr | 1 | ok | 5.89% | - | 0.156 | 475 | 58 | 0.24 | 181 | 20261219T170116Z-e0375e13 |
| whisper.cpp/ggml-base-q5_1 | snr5-pr | 1 | ok | 16.90% | - | 0.048 | 281 | 0 | 0.12 | 57 | 20261219T040843Z-bbdadf30 |
| whisper.cpp/ggml-large-v3 (excluded) | snr5-pr | 1 | ok | 115.13% | - | 1.384 | 4038 | 8 | 2.26 | 2952 | 20261219T094314Z-e4674fd2 |
| whisper.cpp/ggml-large-v3-q5_0 (excluded) | snr5-pr | 1 | ok | 116.70% | - | 1.082 | 2118 | 0 | 0.77 | 1031 | 20261219T072920Z-a8c2867e |
| whisper.cpp/ggml-large-v3-turbo | snr5-pr | 1 | ok | 43.42% | - | 0.771 | 1871 | 0 | 0.84 | 1549 | 20261219T082256Z-45c93584 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | snr5-pr | 1 | ok | 44.01% | - | 0.801 | 869 | 0 | 0.34 | 547 | 20261219T054501Z-db3133d9 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | snr5-pr | 1 | ok | 2.75% | - | 0.637 | 1220 | 0 | 0.54 | 834 | 20261219T062500Z-19fe3858 |
| whisper.cpp/ggml-medium-q5_0 | snr5-pr | 1 | ok | 2.36% | - | 0.436 | 955 | 0 | 0.39 | 514 | 20261219T045620Z-47815b66 |
| whisper.cpp/ggml-small-q5_1 | snr5-pr | 1 | ok | 6.09% | - | 0.152 | 475 | 0 | 0.21 | 181 | 20261219T170204Z-b1c4950f |

### Tier D (public reference)

| Model | Condition | Runs | Status | WER | English-term error | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | clean-cl | 1 | ok | 17.34% | - | 0.047 | 281 | 0 | 0.12 | 57 | 20261219T040859Z-6a6e7c04 |
| whisper.cpp/ggml-large-v3 (excluded) | clean-cl | 1 | ok | 26.09% | - | 1.222 | 4039 | 0 | 2.35 | 2952 | 20261219T094937Z-7c60b6ec |
| whisper.cpp/ggml-large-v3-q5_0 (excluded) | clean-cl | 1 | ok | 70.44% | - | 1.062 | 2118 | 0 | 0.72 | 1031 | 20261219T073447Z-c49c450c |
| whisper.cpp/ggml-large-v3-turbo | clean-cl | 1 | ok | 1.09% | - | 0.893 | 1871 | 0 | 0.86 | 1549 | 20261219T082733Z-0852668d |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | clean-cl | 1 | ok | 1.09% | - | 1.026 | 869 | 0 | 0.35 | 547 | 20261219T055015Z-55a01293 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | clean-cl | 1 | ok | 1.09% | - | 0.663 | 1156 | 0 | 0.50 | 834 | 20261219T062825Z-6b252b40 |
| whisper.cpp/ggml-medium-q5_0 | clean-cl | 1 | ok | 4.93% | - | 0.481 | 954 | 0 | 0.39 | 514 | 20261219T045848Z-0018890b |
| whisper.cpp/ggml-small-q5_1 | clean-cl | 1 | ok | 6.20% | - | 0.169 | 475 | 56 | 0.20 | 181 | 20261219T170256Z-d6a64e6c |
| whisper.cpp/ggml-base-q5_1 | clean-pr | 1 | ok | 14.34% | - | 0.047 | 281 | 0 | 0.12 | 57 | 20261219T040913Z-a10eb0d5 |
| whisper.cpp/ggml-large-v3 (excluded) | clean-pr | 1 | ok | 45.58% | - | 1.593 | 4036 | 0 | 2.33 | 2952 | 20261219T095752Z-3a7042e5 |
| whisper.cpp/ggml-large-v3-q5_0 (excluded) | clean-pr | 1 | ok | 31.63% | - | 1.170 | 2118 | 0 | 0.70 | 1031 | 20261219T074045Z-2800d7d8 |
| whisper.cpp/ggml-large-v3-turbo | clean-pr | 1 | ok | 0.59% | - | 0.747 | 1871 | 0 | 0.84 | 1549 | 20261219T083125Z-e48960ec |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | clean-pr | 1 | ok | 0.59% | - | 0.857 | 870 | 0 | 0.35 | 547 | 20261219T055437Z-9370ba61 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | clean-pr | 1 | ok | 0.59% | - | 0.601 | 1156 | 0 | 0.57 | 834 | 20261219T063130Z-81cf0ef6 |
| whisper.cpp/ggml-medium-q5_0 | clean-pr | 1 | ok | 1.38% | - | 0.480 | 954 | 0 | 0.39 | 514 | 20261219T050116Z-28daf816 |
| whisper.cpp/ggml-small-q5_1 | clean-pr | 1 | ok | 5.50% | - | 0.162 | 475 | 225 | 0.20 | 181 | 20261219T170347Z-7240b9bf |

## Diarization results

### Tier A (silver reference, WER is approximate)

| Model | Condition | Runs | Status | Speakers found | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|
| sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small | real | 3 | ok | 37 | 0.068 | 410 | 0 | 0.00 | 40 | 20261219T095833Z-ddc570ae, 20261219T095911Z-529ba156, 20261219T095950Z-505ea3a8 |
- sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small: over the full 552.7 s of audio (3 run(s)) it output 37 speakers; median RTF 0.068, peak RAM 410 MB. No speaker-turn reference exists, so this is speed, memory and speaker count only, not accuracy.


## Selection

Rule (D9, Q6): among models that fit, the best WER; then the fastest among those within 5% relative WER of the best; ties go to the smaller model. No RTF gate.

### Transcription pick (tiers B+C)

| Model | Status | Pooled WER | WER tier B | WER tier C | Pooled RTF | Size MB |
|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | ok | 28.53% | 39.57% | 17.49% | 0.050 | 57 |
| whisper.cpp/ggml-large-v3-turbo | ok | 26.12% | 8.86% | 43.37% | 0.885 | 1549 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 18.23% | 13.24% | 23.23% | 0.958 | 547 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 28.78% | 12.33% | 45.24% | 0.694 | 834 |
| whisper.cpp/ggml-medium-q5_0 **(pick)** | ok | 5.00% | 7.09% | 2.90% | 0.529 | 514 |
| whisper.cpp/ggml-small-q5_1 | ok | 10.26% | 13.35% | 7.17% | 0.166 | 181 |

Pick: **whisper.cpp/ggml-medium-q5_0**, chosen by rule `best-quality`, decided on tiers B+C.

### Excluded models (early elimination)

These models are left out of the pick on purpose. The reason is the maintainer's; the numbers are what the records show on the tiers they were measured on (their rows stay in the tier tables, marked excluded). Any other model that lacks a condition is still refused as incomplete.

| Model | Reason | Tiers measured | Pooled WER there | Runs |
|---|---|---|---|---|
| whisper.cpp/ggml-large-v3 | dominated on every whole-recording tier already run (A, C, D): pooled WER 70-78% against about 3% for the best, slowest RTF; eliminated early by the maintainer (2026-12-19), not run on tier B or in the split variant | C+D | 70.37% | 9 |
| whisper.cpp/ggml-large-v3-q5_0 | dominated on every whole-recording tier already run (A, C, D): pooled WER 70-78% against about 3% for the best, slowest RTF; eliminated early by the maintainer (2026-12-19), not run on tier B or in the split variant | C+D | 77.51% | 9 |

### Diarization pick

Pick: **sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small**, rule `only-fitting-candidate`. Only one candidate is eligible (D10, Q9) and no tier has a speaker-turn reference, so DER was not measured: the pick rests on fit and speed alone.

## Candidates not run (not-eligible, D10/Q9)

- nemo/parakeet-tdt-0.6b-v3: .nemo checkpoint only: no ONNX or ggml version on disk (D10, Q9); a sherpa-onnx package would need a download (Q10)
- nemo/canary-1b-v2: .nemo checkpoint only: no ONNX or ggml version (D10, Q9)
- hf/Qwen3-ASR-0.6B: safetensors only: no ONNX or ggml version (D10, Q9)
- hf/Qwen3-ASR-1.7B: safetensors only: no ONNX or ggml version (D10, Q9)
- hf/granite-speech-4.1-2b: safetensors only: no ONNX or ggml version (D10, Q9)
- cohere/transcribe: gated model, not downloaded, and no ONNX or ggml version (D10, Q9)
- pyannote-community-1: PyTorch .bin weights; no published ONNX export confirmed; D10 forbids Python and Q9 forbids new downloads.
- diarizen-wavlm-large-s80-md-v2: PyTorch .bin weights; no published ONNX export confirmed; non-commercial licence; D10 forbids Python.
- diarizen-wavlm-large-s80-md: PyTorch .bin weights; no published ONNX export confirmed; non-commercial licence; D10 forbids Python.
- sortformer-streaming-4spk-v2.1: NeMo .nemo checkpoint; no published ONNX export confirmed; weak beyond four speakers; D10 forbids Python.
- sortformer-4spk-v1: NeMo .nemo checkpoint; no published ONNX export confirmed; non-commercial licence; weak beyond four speakers; D10 forbids Python.

## Variant and reruns

The tables and picks above use the **whole** variant (the whole recording decoded in one pass).

Runs superseded by a later run tagged `rerun` (kept on disk, excluded from the tables and picks): 20261219T041836Z-5cd87014, 20261219T041928Z-46200ad1, 20261219T042017Z-2570d856, 20261219T042336Z-af80a112, 20261219T042707Z-976ae6e5, 20261219T043005Z-f2e518a4.

## Cross-model agreement on tier A

Computed offline from the transcripts already recorded (no extra runs). Cell (row X, column Y) is the WER of model X measured with model Y's transcript as the reference. This is **agreement, not accuracy**: the last column compares each model with the approximate silver reference (D8), whose own error rate is unknown.

| Hypothesis \ Reference | whisper.cpp/ggml-base-q5_1 | whisper.cpp/ggml-large-v3 | whisper.cpp/ggml-large-v3-q5_0 | whisper.cpp/ggml-large-v3-turbo | whisper.cpp/ggml-large-v3-turbo-q5_0 | whisper.cpp/ggml-large-v3-turbo-q8_0 | whisper.cpp/ggml-medium-q5_0 | whisper.cpp/ggml-small-q5_1 | silver reference |
|---|---|---|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | - | 44.95% | 48.45% | 44.60% | 41.78% | 43.61% | 41.98% | 43.01% | 49.57% |
| whisper.cpp/ggml-large-v3 | 46.69% | - | 34.21% | 27.23% | 22.11% | 24.07% | 25.70% | 35.42% | 34.42% |
| whisper.cpp/ggml-large-v3-q5_0 | 44.05% | 29.95% | - | 30.87% | 27.61% | 31.06% | 29.54% | 36.24% | 39.97% |
| whisper.cpp/ggml-large-v3-turbo | 44.52% | 26.17% | 33.89% | - | 16.55% | 14.46% | 24.21% | 32.83% | 31.77% |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | 40.07% | 20.42% | 29.12% | 15.90% | - | 15.65% | 17.15% | 26.69% | 28.76% |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | 42.77% | 22.73% | 33.51% | 14.20% | 16.00% | - | 23.53% | 31.50% | 32.02% |
| whisper.cpp/ggml-medium-q5_0 | 39.72% | 23.41% | 30.73% | 22.95% | 16.92% | 22.70% | - | 25.43% | 32.42% |
| whisper.cpp/ggml-small-q5_1 | 39.84% | 31.58% | 36.92% | 30.46% | 25.78% | 29.75% | 24.89% | - | 37.77% |

## Run log (chronological)

Every recorded attempt, including failures and models that do not fit.

| Started (UTC) | Run ID | Task | Tier | Condition | Model | Status | Detail |
|---|---|---|---|---|---|---|---|
| 2026-12-19T04:04:14Z | 20261219T040549Z-aadeb04e | transcribe | A | real | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T04:05:50Z | 20261219T040700Z-975a58e9 | transcribe | A | real | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T04:07:01Z | 20261219T040743Z-b770f141 | transcribe | A | real | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T04:07:44Z | 20261219T040758Z-8a2b52d4 | transcribe | C | snr0-pr | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T04:07:59Z | 20261219T040813Z-9863af34 | transcribe | C | snr10-pr | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T04:08:14Z | 20261219T040828Z-cf133092 | transcribe | C | snr20-pr | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T04:08:29Z | 20261219T040843Z-bbdadf30 | transcribe | C | snr5-pr | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T04:08:44Z | 20261219T040859Z-6a6e7c04 | transcribe | D | clean-cl | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T04:08:59Z | 20261219T040913Z-a10eb0d5 | transcribe | D | clean-pr | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T04:09:15Z | 20261219T041103Z-78634aa8 | transcribe | A | real | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T04:11:04Z | 20261219T041402Z-1d1e99e6 | transcribe | A | real | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T04:14:03Z | 20261219T041749Z-9dcd5119 | transcribe | A | real | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T04:17:50Z | 20261219T041836Z-5cd87014 | transcribe | C | snr0-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T04:18:37Z | 20261219T041928Z-46200ad1 | transcribe | C | snr10-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T04:19:29Z | 20261219T042017Z-2570d856 | transcribe | C | snr20-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T04:20:18Z | 20261219T042336Z-af80a112 | transcribe | C | snr5-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T04:23:38Z | 20261219T042707Z-976ae6e5 | transcribe | D | clean-cl | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T04:27:09Z | 20261219T043005Z-f2e518a4 | transcribe | D | clean-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T04:30:07Z | 20261219T043619Z-b253a046 | transcribe | A | real | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T04:36:22Z | 20261219T044117Z-8766e96e | transcribe | A | real | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T04:41:20Z | 20261219T044657Z-3a68e142 | transcribe | A | real | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T04:46:59Z | 20261219T044925Z-2cb619e8 | transcribe | C | snr0-pr | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T04:49:27Z | 20261219T045150Z-0d9678cc | transcribe | C | snr10-pr | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T04:51:53Z | 20261219T045405Z-5418e609 | transcribe | C | snr20-pr | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T04:54:07Z | 20261219T045620Z-47815b66 | transcribe | C | snr5-pr | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T04:56:22Z | 20261219T045848Z-0018890b | transcribe | D | clean-cl | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T04:58:50Z | 20261219T050116Z-28daf816 | transcribe | D | clean-pr | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T05:01:19Z | 20261219T050947Z-03e0af89 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-19T05:09:50Z | 20261219T051824Z-4cc76dbb | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-19T05:18:27Z | 20261219T052702Z-6489e04b | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-19T05:27:05Z | 20261219T053140Z-0e18ffe2 | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-19T05:31:43Z | 20261219T053637Z-f5273e39 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-19T05:36:39Z | 20261219T054057Z-599a3815 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-19T05:40:59Z | 20261219T054501Z-db3133d9 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-19T05:45:04Z | 20261219T055015Z-55a01293 | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-19T05:50:17Z | 20261219T055437Z-9370ba61 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-19T05:54:40Z | 20261219T060034Z-f57c5801 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-19T06:00:38Z | 20261219T060627Z-c16f0796 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-19T06:06:31Z | 20261219T061222Z-9fbce790 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-19T06:12:25Z | 20261219T061533Z-f24dfb4b | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-19T06:15:36Z | 20261219T061834Z-fc97795f | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-19T06:18:37Z | 20261219T062144Z-7694c5c3 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-19T06:21:47Z | 20261219T062500Z-19fe3858 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-19T06:25:03Z | 20261219T062825Z-6b252b40 | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-19T06:28:28Z | 20261219T063130Z-81cf0ef6 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-19T06:31:34Z | 20261219T064244Z-7e160b9e | transcribe | A | real | whisper.cpp/ggml-large-v3-q5_0 | ok |  |
| 2026-12-19T06:42:48Z | 20261219T065356Z-f33c9721 | transcribe | A | real | whisper.cpp/ggml-large-v3-q5_0 | ok |  |
| 2026-12-19T06:54:00Z | 20261219T070512Z-bd2b3dc5 | transcribe | A | real | whisper.cpp/ggml-large-v3-q5_0 | ok |  |
| 2026-12-19T07:05:16Z | 20261219T071209Z-537816d4 | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-q5_0 | ok |  |
| 2026-12-19T07:12:13Z | 20261219T071814Z-50d6a625 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-q5_0 | ok |  |
| 2026-12-19T07:18:18Z | 20261219T072348Z-2783b47c | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-q5_0 | ok |  |
| 2026-12-19T07:23:52Z | 20261219T072920Z-a8c2867e | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-q5_0 | ok |  |
| 2026-12-19T07:29:24Z | 20261219T073447Z-c49c450c | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-q5_0 | ok |  |
| 2026-12-19T07:34:51Z | 20261219T074045Z-2800d7d8 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-q5_0 | ok |  |
| 2026-12-19T07:40:51Z | 20261219T074929Z-e9c3ac28 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-19T07:49:35Z | 20261219T075810Z-a792a6cb | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-19T07:58:16Z | 20261219T080655Z-f4a7a22c | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-19T08:07:01Z | 20261219T081056Z-914d8f9f | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-19T08:11:02Z | 20261219T081457Z-3ab3c2c4 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-19T08:15:03Z | 20261219T081856Z-087d2026 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-19T08:19:02Z | 20261219T082256Z-45c93584 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-19T08:23:02Z | 20261219T082733Z-0852668d | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-19T08:27:39Z | 20261219T083125Z-e48960ec | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-19T08:31:37Z | 20261219T084700Z-ee527d4a | transcribe | A | real | whisper.cpp/ggml-large-v3 | ok |  |
| 2026-12-19T08:47:12Z | 20261219T090222Z-2827a3ef | transcribe | A | real | whisper.cpp/ggml-large-v3 | ok |  |
| 2026-12-19T09:02:34Z | 20261219T091741Z-65147b86 | transcribe | A | real | whisper.cpp/ggml-large-v3 | ok |  |
| 2026-12-19T09:17:52Z | 20261219T092338Z-bf48fb9d | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3 | ok |  |
| 2026-12-19T09:23:49Z | 20261219T093107Z-aeb1ea87 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3 | ok |  |
| 2026-12-19T09:31:18Z | 20261219T093602Z-dd199dd7 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3 | ok |  |
| 2026-12-19T09:36:13Z | 20261219T094314Z-e4674fd2 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3 | ok |  |
| 2026-12-19T09:43:25Z | 20261219T094937Z-7c60b6ec | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3 | ok |  |
| 2026-12-19T09:49:48Z | 20261219T095752Z-3a7042e5 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3 | ok |  |
| 2026-12-19T09:57:53Z | 20261219T095833Z-ddc570ae | diarize | A | real | sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small | ok |  |
| 2026-12-19T09:58:33Z | 20261219T095911Z-529ba156 | diarize | A | real | sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small | ok |  |
| 2026-12-19T09:59:12Z | 20261219T095950Z-505ea3a8 | diarize | A | real | sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small | ok |  |
| 2026-12-19T16:58:48Z | 20261219T165938Z-ec562552 | transcribe | C | snr0-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T16:59:39Z | 20261219T170027Z-4938b94e | transcribe | C | snr10-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:00:29Z | 20261219T170116Z-e0375e13 | transcribe | C | snr20-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:01:17Z | 20261219T170204Z-b1c4950f | transcribe | C | snr5-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:02:05Z | 20261219T170256Z-d6a64e6c | transcribe | D | clean-cl | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:02:58Z | 20261219T170347Z-7240b9bf | transcribe | D | clean-pr | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:03:48Z | 20261219T170402Z-163fc4f5 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T17:04:02Z | 20261219T170409Z-eb0aaf1f | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T17:04:10Z | 20261219T170418Z-6f22328f | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T17:04:19Z | 20261219T170430Z-50358bfc | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T17:04:30Z | 20261219T170440Z-bf33c217 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T17:04:41Z | 20261219T170449Z-73e390d8 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-19T17:04:50Z | 20261219T170527Z-a9fb19b5 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:05:28Z | 20261219T170546Z-758f0913 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:05:47Z | 20261219T170618Z-5882aafd | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:06:19Z | 20261219T170654Z-15739e65 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:06:55Z | 20261219T170725Z-27b4aa71 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:07:26Z | 20261219T170759Z-59604551 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-19T17:08:02Z | 20261219T170954Z-367eaca4 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T17:09:57Z | 20261219T171054Z-08228195 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T17:10:57Z | 20261219T171230Z-ffed0139 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-19T17:12:32Z | 20261219T171409Z-f7da837b | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-20T04:46:12Z | 20261220T044827Z-fb8a782e | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-20T04:48:30Z | 20261220T045037Z-c24bc6aa | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-20T04:50:40Z | 20261220T045445Z-aebdd6a3 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T04:54:48Z | 20261220T045623Z-44712f1b | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T04:56:26Z | 20261220T045919Z-8da046f1 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T04:59:22Z | 20261220T050229Z-7593e594 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T05:02:32Z | 20261220T050501Z-ebce824f | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T05:05:04Z | 20261220T050900Z-fdbe6324 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T05:09:04Z | 20261220T051143Z-a3f34584 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T05:11:46Z | 20261220T051257Z-610e128f | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T05:13:01Z | 20261220T051531Z-a376566f | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T05:15:35Z | 20261220T051807Z-99633bd0 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T05:18:10Z | 20261220T052005Z-8aa1923b | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T05:20:09Z | 20261220T052257Z-ac462790 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T05:23:04Z | 20261220T052623Z-2c0013e2 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T05:26:30Z | 20261220T052806Z-e75bb2c8 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T05:28:13Z | 20261220T053049Z-63723c5e | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T05:30:55Z | 20261220T053406Z-eb39b10b | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T05:34:12Z | 20261220T053643Z-811587ee | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T05:36:49Z | 20261220T054104Z-b675850d | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T05:41:06Z | 20261220T054146Z-143fac86 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-20T05:41:47Z | 20261220T054205Z-66af7778 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-20T05:42:07Z | 20261220T054234Z-dca0e135 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-20T05:42:35Z | 20261220T054249Z-8d0e0386 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-20T05:42:50Z | 20261220T054305Z-8fc046dd | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-20T05:43:07Z | 20261220T054325Z-791c3fd8 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-base-q5_1 | ok |  |
| 2026-12-20T05:43:27Z | 20261220T054459Z-0e17ce42 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-20T05:45:01Z | 20261220T054547Z-74b8f248 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-20T05:45:48Z | 20261220T054714Z-19cc1624 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-20T05:47:15Z | 20261220T054832Z-4255b7d1 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-20T05:48:34Z | 20261220T054921Z-fafb7fb9 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-20T05:49:22Z | 20261220T055028Z-5e8da9d4 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-small-q5_1 | ok |  |
| 2026-12-20T05:50:31Z | 20261220T055349Z-7867a9eb | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-20T05:53:51Z | 20261220T055525Z-fff5d26d | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-20T05:55:28Z | 20261220T055819Z-07f8b110 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-20T05:58:22Z | 20261220T060119Z-13b6a0a8 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-20T06:01:22Z | 20261220T060418Z-a976cfab | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-20T06:04:21Z | 20261220T060746Z-7039daa4 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-medium-q5_0 | ok |  |
| 2026-12-20T06:07:49Z | 20261220T061146Z-389ef6aa | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T06:11:49Z | 20261220T061346Z-8c245142 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T06:13:48Z | 20261220T061839Z-46b85cc2 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T06:18:42Z | 20261220T062243Z-db9650ed | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T06:22:46Z | 20261220T062606Z-6ddc4ef6 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T06:26:09Z | 20261220T062942Z-dd9a5985 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok |  |
| 2026-12-20T06:29:46Z | 20261220T063231Z-87ed7914 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T06:32:35Z | 20261220T063358Z-cfea6a0d | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T06:34:02Z | 20261220T063704Z-3f717f8e | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T06:37:08Z | 20261220T064002Z-d7171a0f | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T06:40:06Z | 20261220T064243Z-e712bee6 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T06:42:47Z | 20261220T064524Z-7059bdfe | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok |  |
| 2026-12-20T06:45:31Z | 20261220T064908Z-2efb6952 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T06:49:14Z | 20261220T065102Z-2e12a291 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T06:51:08Z | 20261220T065501Z-f886c839 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T06:55:07Z | 20261220T065902Z-3be18d64 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T06:59:08Z | 20261220T070223Z-eb8d27f4 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo | ok |  |
| 2026-12-20T07:02:28Z | 20261220T070551Z-7b6511cf | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo | ok |  |

Attempts that produced no record: none.

## Run index

Every run behind the tables above. Records are immutable and stay git-ignored; hashes are SHA-256 prefixes (12 characters), the settings hash covers the run's recorded settings.

| Run ID | Task | Tier | Condition | Model | Status | Audio SHA-256 | Model file SHA-256 | Settings hash | tinto commit | Started (UTC) |
|---|---|---|---|---|---|---|---|---|---|---|
| 20261219T095833Z-ddc570ae | diarize | A | real | sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small | ok | af54e0d15a05 | d582f4b4c6b4 | 9e31aa05b801 | 41f8c6e04a02 | 2026-12-19T09:57:53Z |
| 20261219T095911Z-529ba156 | diarize | A | real | sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small | ok | af54e0d15a05 | d582f4b4c6b4 | 9e31aa05b801 | 41f8c6e04a02 | 2026-12-19T09:58:33Z |
| 20261219T095950Z-505ea3a8 | diarize | A | real | sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small | ok | af54e0d15a05 | d582f4b4c6b4 | 9e31aa05b801 | 41f8c6e04a02 | 2026-12-19T09:59:12Z |
| 20261219T040549Z-aadeb04e | transcribe | A | real | whisper.cpp/ggml-base-q5_1 | ok | af54e0d15a05 | 422f1ae452ad | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T04:04:14Z |
| 20261219T040700Z-975a58e9 | transcribe | A | real | whisper.cpp/ggml-base-q5_1 | ok | af54e0d15a05 | 422f1ae452ad | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T04:05:50Z |
| 20261219T040743Z-b770f141 | transcribe | A | real | whisper.cpp/ggml-base-q5_1 | ok | af54e0d15a05 | 422f1ae452ad | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T04:07:01Z |
| 20261219T084700Z-ee527d4a | transcribe | A | real | whisper.cpp/ggml-large-v3 | ok | af54e0d15a05 | 64d182b440b9 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T08:31:37Z |
| 20261219T090222Z-2827a3ef | transcribe | A | real | whisper.cpp/ggml-large-v3 | ok | af54e0d15a05 | 64d182b440b9 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T08:47:12Z |
| 20261219T091741Z-65147b86 | transcribe | A | real | whisper.cpp/ggml-large-v3 | ok | af54e0d15a05 | 64d182b440b9 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T09:02:34Z |
| 20261219T064244Z-7e160b9e | transcribe | A | real | whisper.cpp/ggml-large-v3-q5_0 | ok | af54e0d15a05 | d75795ecff3f | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T06:31:34Z |
| 20261219T065356Z-f33c9721 | transcribe | A | real | whisper.cpp/ggml-large-v3-q5_0 | ok | af54e0d15a05 | d75795ecff3f | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T06:42:48Z |
| 20261219T070512Z-bd2b3dc5 | transcribe | A | real | whisper.cpp/ggml-large-v3-q5_0 | ok | af54e0d15a05 | d75795ecff3f | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T06:54:00Z |
| 20261219T074929Z-e9c3ac28 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo | ok | af54e0d15a05 | 1fc70f774d38 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T07:40:51Z |
| 20261219T075810Z-a792a6cb | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo | ok | af54e0d15a05 | 1fc70f774d38 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T07:49:35Z |
| 20261219T080655Z-f4a7a22c | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo | ok | af54e0d15a05 | 1fc70f774d38 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T07:58:16Z |
| 20261219T050947Z-03e0af89 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | af54e0d15a05 | 394221709cd5 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T05:01:19Z |
| 20261219T051824Z-4cc76dbb | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | af54e0d15a05 | 394221709cd5 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T05:09:50Z |
| 20261219T052702Z-6489e04b | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | af54e0d15a05 | 394221709cd5 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T05:18:27Z |
| 20261219T060034Z-f57c5801 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | af54e0d15a05 | 317eb69c1167 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T05:54:40Z |
| 20261219T060627Z-c16f0796 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | af54e0d15a05 | 317eb69c1167 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T06:00:38Z |
| 20261219T061222Z-9fbce790 | transcribe | A | real | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | af54e0d15a05 | 317eb69c1167 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T06:06:31Z |
| 20261219T043619Z-b253a046 | transcribe | A | real | whisper.cpp/ggml-medium-q5_0 | ok | af54e0d15a05 | 19fea4b380c3 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T04:30:07Z |
| 20261219T044117Z-8766e96e | transcribe | A | real | whisper.cpp/ggml-medium-q5_0 | ok | af54e0d15a05 | 19fea4b380c3 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T04:36:22Z |
| 20261219T044657Z-3a68e142 | transcribe | A | real | whisper.cpp/ggml-medium-q5_0 | ok | af54e0d15a05 | 19fea4b380c3 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T04:41:20Z |
| 20261219T041103Z-78634aa8 | transcribe | A | real | whisper.cpp/ggml-small-q5_1 | ok | af54e0d15a05 | ae85e4a935d7 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T04:09:15Z |
| 20261219T041402Z-1d1e99e6 | transcribe | A | real | whisper.cpp/ggml-small-q5_1 | ok | af54e0d15a05 | ae85e4a935d7 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T04:11:04Z |
| 20261219T041749Z-9dcd5119 | transcribe | A | real | whisper.cpp/ggml-small-q5_1 | ok | af54e0d15a05 | ae85e4a935d7 | 76001a83e5db | 41f8c6e04a02 | 2026-12-19T04:14:03Z |
| 20261219T170402Z-163fc4f5 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-base-q5_1 | ok | 792ec9629992 | 422f1ae452ad | 9259dd9f57e9 | b7a2dd5b489f | 2026-12-19T17:03:48Z |
| 20261220T054146Z-143fac86 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-base-q5_1 | ok | 792ec9629992 | 422f1ae452ad | 60d1247a99e4 | b7a2dd5b489f | 2026-12-20T05:41:06Z |
| 20261220T052623Z-2c0013e2 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo | ok | 792ec9629992 | 1fc70f774d38 | 9259dd9f57e9 | b7a2dd5b489f | 2026-12-20T05:23:04Z |
| 20261220T064908Z-2efb6952 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo | ok | 792ec9629992 | 1fc70f774d38 | 60d1247a99e4 | b7a2dd5b489f | 2026-12-20T06:45:31Z |
| 20261220T045445Z-aebdd6a3 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 792ec9629992 | 394221709cd5 | 9259dd9f57e9 | b7a2dd5b489f | 2026-12-20T04:50:40Z |
| 20261220T061146Z-389ef6aa | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 792ec9629992 | 394221709cd5 | 60d1247a99e4 | b7a2dd5b489f | 2026-12-20T06:07:49Z |
| 20261220T051143Z-a3f34584 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 792ec9629992 | 317eb69c1167 | 9259dd9f57e9 | b7a2dd5b489f | 2026-12-20T05:09:04Z |
| 20261220T063231Z-87ed7914 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 792ec9629992 | 317eb69c1167 | 60d1247a99e4 | b7a2dd5b489f | 2026-12-20T06:29:46Z |
| 20261219T170954Z-367eaca4 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-medium-q5_0 | ok | 792ec9629992 | 19fea4b380c3 | 9259dd9f57e9 | b7a2dd5b489f | 2026-12-19T17:08:02Z |
| 20261220T055349Z-7867a9eb | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-medium-q5_0 | ok | 792ec9629992 | 19fea4b380c3 | 60d1247a99e4 | b7a2dd5b489f | 2026-12-20T05:50:31Z |
| 20261219T170527Z-a9fb19b5 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-small-q5_1 | ok | 792ec9629992 | ae85e4a935d7 | 9259dd9f57e9 | b7a2dd5b489f | 2026-12-19T17:04:50Z |
| 20261220T054459Z-0e17ce42 | transcribe | B | talk-Bk_ee1E7Vfg | whisper.cpp/ggml-small-q5_1 | ok | 792ec9629992 | ae85e4a935d7 | 60d1247a99e4 | b7a2dd5b489f | 2026-12-20T05:43:27Z |
| 20261219T170418Z-6f22328f | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-base-q5_1 | ok | d362b3925fb1 | 422f1ae452ad | 36969b8a9c59 | b7a2dd5b489f | 2026-12-19T17:04:10Z |
| 20261220T054234Z-dca0e135 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-base-q5_1 | ok | d362b3925fb1 | 422f1ae452ad | fe6f81c32338 | b7a2dd5b489f | 2026-12-20T05:42:07Z |
| 20261220T053049Z-63723c5e | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo | ok | d362b3925fb1 | 1fc70f774d38 | 36969b8a9c59 | b7a2dd5b489f | 2026-12-20T05:28:13Z |
| 20261220T065501Z-f886c839 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo | ok | d362b3925fb1 | 1fc70f774d38 | fe6f81c32338 | b7a2dd5b489f | 2026-12-20T06:51:08Z |
| 20261220T045919Z-8da046f1 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | d362b3925fb1 | 394221709cd5 | 36969b8a9c59 | b7a2dd5b489f | 2026-12-20T04:56:26Z |
| 20261220T061839Z-46b85cc2 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | d362b3925fb1 | 394221709cd5 | fe6f81c32338 | b7a2dd5b489f | 2026-12-20T06:13:48Z |
| 20261220T051531Z-a376566f | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | d362b3925fb1 | 317eb69c1167 | 36969b8a9c59 | b7a2dd5b489f | 2026-12-20T05:13:01Z |
| 20261220T063704Z-3f717f8e | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | d362b3925fb1 | 317eb69c1167 | fe6f81c32338 | b7a2dd5b489f | 2026-12-20T06:34:02Z |
| 20261219T171230Z-ffed0139 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-medium-q5_0 | ok | d362b3925fb1 | 19fea4b380c3 | 36969b8a9c59 | b7a2dd5b489f | 2026-12-19T17:10:57Z |
| 20261220T055819Z-07f8b110 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-medium-q5_0 | ok | d362b3925fb1 | 19fea4b380c3 | fe6f81c32338 | b7a2dd5b489f | 2026-12-20T05:55:28Z |
| 20261219T170618Z-5882aafd | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-small-q5_1 | ok | d362b3925fb1 | ae85e4a935d7 | 36969b8a9c59 | b7a2dd5b489f | 2026-12-19T17:05:47Z |
| 20261220T054714Z-19cc1624 | transcribe | B | talk-KMyOdy1DtKQ | whisper.cpp/ggml-small-q5_1 | ok | d362b3925fb1 | ae85e4a935d7 | fe6f81c32338 | b7a2dd5b489f | 2026-12-20T05:45:48Z |
| 20261219T170430Z-50358bfc | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-base-q5_1 | ok | 8db8a424b008 | 422f1ae452ad | e963233c2016 | b7a2dd5b489f | 2026-12-19T17:04:19Z |
| 20261220T054249Z-8d0e0386 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-base-q5_1 | ok | 8db8a424b008 | 422f1ae452ad | 5836d6cd93ae | b7a2dd5b489f | 2026-12-20T05:42:35Z |
| 20261220T053406Z-eb39b10b | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo | ok | 8db8a424b008 | 1fc70f774d38 | e963233c2016 | b7a2dd5b489f | 2026-12-20T05:30:55Z |
| 20261220T065902Z-3be18d64 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo | ok | 8db8a424b008 | 1fc70f774d38 | 5836d6cd93ae | b7a2dd5b489f | 2026-12-20T06:55:07Z |
| 20261220T050229Z-7593e594 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 8db8a424b008 | 394221709cd5 | e963233c2016 | b7a2dd5b489f | 2026-12-20T04:59:22Z |
| 20261220T062243Z-db9650ed | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 8db8a424b008 | 394221709cd5 | 5836d6cd93ae | b7a2dd5b489f | 2026-12-20T06:18:42Z |
| 20261220T051807Z-99633bd0 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 8db8a424b008 | 317eb69c1167 | e963233c2016 | b7a2dd5b489f | 2026-12-20T05:15:35Z |
| 20261220T064002Z-d7171a0f | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 8db8a424b008 | 317eb69c1167 | 5836d6cd93ae | b7a2dd5b489f | 2026-12-20T06:37:08Z |
| 20261219T171409Z-f7da837b | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-medium-q5_0 | ok | 8db8a424b008 | 19fea4b380c3 | e963233c2016 | b7a2dd5b489f | 2026-12-19T17:12:32Z |
| 20261220T060119Z-13b6a0a8 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-medium-q5_0 | ok | 8db8a424b008 | 19fea4b380c3 | 5836d6cd93ae | b7a2dd5b489f | 2026-12-20T05:58:22Z |
| 20261219T170654Z-15739e65 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-small-q5_1 | ok | 8db8a424b008 | ae85e4a935d7 | e963233c2016 | b7a2dd5b489f | 2026-12-19T17:06:19Z |
| 20261220T054832Z-4255b7d1 | transcribe | B | talk-QLZ71ArOIjo | whisper.cpp/ggml-small-q5_1 | ok | 8db8a424b008 | ae85e4a935d7 | 5836d6cd93ae | b7a2dd5b489f | 2026-12-20T05:47:15Z |
| 20261219T170440Z-bf33c217 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-base-q5_1 | ok | 1d1e8afec4a7 | 422f1ae452ad | f49700649d34 | b7a2dd5b489f | 2026-12-19T17:04:30Z |
| 20261220T054305Z-8fc046dd | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-base-q5_1 | ok | 1d1e8afec4a7 | 422f1ae452ad | 014aac130bc6 | b7a2dd5b489f | 2026-12-20T05:42:50Z |
| 20261220T053643Z-811587ee | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo | ok | 1d1e8afec4a7 | 1fc70f774d38 | f49700649d34 | b7a2dd5b489f | 2026-12-20T05:34:12Z |
| 20261220T070223Z-eb8d27f4 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo | ok | 1d1e8afec4a7 | 1fc70f774d38 | 014aac130bc6 | b7a2dd5b489f | 2026-12-20T06:59:08Z |
| 20261220T050501Z-ebce824f | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 1d1e8afec4a7 | 394221709cd5 | f49700649d34 | b7a2dd5b489f | 2026-12-20T05:02:32Z |
| 20261220T062606Z-6ddc4ef6 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 1d1e8afec4a7 | 394221709cd5 | 014aac130bc6 | b7a2dd5b489f | 2026-12-20T06:22:46Z |
| 20261220T052005Z-8aa1923b | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 1d1e8afec4a7 | 317eb69c1167 | f49700649d34 | b7a2dd5b489f | 2026-12-20T05:18:10Z |
| 20261220T064243Z-e712bee6 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 1d1e8afec4a7 | 317eb69c1167 | 014aac130bc6 | b7a2dd5b489f | 2026-12-20T06:40:06Z |
| 20261220T044827Z-fb8a782e | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-medium-q5_0 | ok | 1d1e8afec4a7 | 19fea4b380c3 | f49700649d34 | b7a2dd5b489f | 2026-12-20T04:46:12Z |
| 20261220T060418Z-a976cfab | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-medium-q5_0 | ok | 1d1e8afec4a7 | 19fea4b380c3 | 014aac130bc6 | b7a2dd5b489f | 2026-12-20T06:01:22Z |
| 20261219T170725Z-27b4aa71 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-small-q5_1 | ok | 1d1e8afec4a7 | ae85e4a935d7 | f49700649d34 | b7a2dd5b489f | 2026-12-19T17:06:55Z |
| 20261220T054921Z-fafb7fb9 | transcribe | B | talk-StB-qZ6lLLE | whisper.cpp/ggml-small-q5_1 | ok | 1d1e8afec4a7 | ae85e4a935d7 | 014aac130bc6 | b7a2dd5b489f | 2026-12-20T05:48:34Z |
| 20261219T170449Z-73e390d8 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-base-q5_1 | ok | 10e3ff396871 | 422f1ae452ad | a035338ab346 | b7a2dd5b489f | 2026-12-19T17:04:41Z |
| 20261220T054325Z-791c3fd8 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-base-q5_1 | ok | 10e3ff396871 | 422f1ae452ad | 2c2dfb78e24d | b7a2dd5b489f | 2026-12-20T05:43:07Z |
| 20261220T054104Z-b675850d | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo | ok | 10e3ff396871 | 1fc70f774d38 | a035338ab346 | b7a2dd5b489f | 2026-12-20T05:36:49Z |
| 20261220T070551Z-7b6511cf | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo | ok | 10e3ff396871 | 1fc70f774d38 | 2c2dfb78e24d | b7a2dd5b489f | 2026-12-20T07:02:28Z |
| 20261220T050900Z-fdbe6324 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 10e3ff396871 | 394221709cd5 | a035338ab346 | b7a2dd5b489f | 2026-12-20T05:05:04Z |
| 20261220T062942Z-dd9a5985 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 10e3ff396871 | 394221709cd5 | 2c2dfb78e24d | b7a2dd5b489f | 2026-12-20T06:26:09Z |
| 20261220T052257Z-ac462790 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 10e3ff396871 | 317eb69c1167 | a035338ab346 | b7a2dd5b489f | 2026-12-20T05:20:09Z |
| 20261220T064524Z-7059bdfe | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 10e3ff396871 | 317eb69c1167 | 2c2dfb78e24d | b7a2dd5b489f | 2026-12-20T06:42:47Z |
| 20261220T045037Z-c24bc6aa | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-medium-q5_0 | ok | 10e3ff396871 | 19fea4b380c3 | a035338ab346 | b7a2dd5b489f | 2026-12-20T04:48:30Z |
| 20261220T060746Z-7039daa4 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-medium-q5_0 | ok | 10e3ff396871 | 19fea4b380c3 | 2c2dfb78e24d | b7a2dd5b489f | 2026-12-20T06:04:21Z |
| 20261219T170759Z-59604551 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-small-q5_1 | ok | 10e3ff396871 | ae85e4a935d7 | a035338ab346 | b7a2dd5b489f | 2026-12-19T17:07:26Z |
| 20261220T055028Z-5e8da9d4 | transcribe | B | talk-XWxEXq1Vlp8 | whisper.cpp/ggml-small-q5_1 | ok | 10e3ff396871 | ae85e4a935d7 | 2c2dfb78e24d | b7a2dd5b489f | 2026-12-20T05:49:22Z |
| 20261219T170409Z-eb0aaf1f | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-base-q5_1 | ok | f4f7a99bfb2a | 422f1ae452ad | b48c1ffd4932 | b7a2dd5b489f | 2026-12-19T17:04:02Z |
| 20261220T054205Z-66af7778 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-base-q5_1 | ok | f4f7a99bfb2a | 422f1ae452ad | d1dce976613a | b7a2dd5b489f | 2026-12-20T05:41:47Z |
| 20261220T052806Z-e75bb2c8 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo | ok | f4f7a99bfb2a | 1fc70f774d38 | b48c1ffd4932 | b7a2dd5b489f | 2026-12-20T05:26:30Z |
| 20261220T065102Z-2e12a291 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo | ok | f4f7a99bfb2a | 1fc70f774d38 | d1dce976613a | b7a2dd5b489f | 2026-12-20T06:49:14Z |
| 20261220T045623Z-44712f1b | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | f4f7a99bfb2a | 394221709cd5 | b48c1ffd4932 | b7a2dd5b489f | 2026-12-20T04:54:48Z |
| 20261220T061346Z-8c245142 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | f4f7a99bfb2a | 394221709cd5 | d1dce976613a | b7a2dd5b489f | 2026-12-20T06:11:49Z |
| 20261220T051257Z-610e128f | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | f4f7a99bfb2a | 317eb69c1167 | b48c1ffd4932 | b7a2dd5b489f | 2026-12-20T05:11:46Z |
| 20261220T063358Z-cfea6a0d | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | f4f7a99bfb2a | 317eb69c1167 | d1dce976613a | b7a2dd5b489f | 2026-12-20T06:32:35Z |
| 20261219T171054Z-08228195 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-medium-q5_0 | ok | f4f7a99bfb2a | 19fea4b380c3 | b48c1ffd4932 | b7a2dd5b489f | 2026-12-19T17:09:57Z |
| 20261220T055525Z-fff5d26d | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-medium-q5_0 | ok | f4f7a99bfb2a | 19fea4b380c3 | d1dce976613a | b7a2dd5b489f | 2026-12-20T05:53:51Z |
| 20261219T170546Z-758f0913 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-small-q5_1 | ok | f4f7a99bfb2a | ae85e4a935d7 | b48c1ffd4932 | b7a2dd5b489f | 2026-12-19T17:05:28Z |
| 20261220T054547Z-74b8f248 | transcribe | B | talk-fwbdRtVelzY | whisper.cpp/ggml-small-q5_1 | ok | f4f7a99bfb2a | ae85e4a935d7 | d1dce976613a | b7a2dd5b489f | 2026-12-20T05:45:01Z |
| 20261219T040758Z-8a2b52d4 | transcribe | C | snr0-pr | whisper.cpp/ggml-base-q5_1 | ok | 9721bcfdd9a5 | 422f1ae452ad | 875ade4288df | 41f8c6e04a02 | 2026-12-19T04:07:44Z |
| 20261219T092338Z-bf48fb9d | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3 | ok | 9721bcfdd9a5 | 64d182b440b9 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T09:17:52Z |
| 20261219T071209Z-537816d4 | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | 9721bcfdd9a5 | d75795ecff3f | 875ade4288df | 41f8c6e04a02 | 2026-12-19T07:05:16Z |
| 20261219T081056Z-914d8f9f | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-turbo | ok | 9721bcfdd9a5 | 1fc70f774d38 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T08:07:01Z |
| 20261219T053140Z-0e18ffe2 | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 9721bcfdd9a5 | 394221709cd5 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T05:27:05Z |
| 20261219T061533Z-f24dfb4b | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 9721bcfdd9a5 | 317eb69c1167 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T06:12:25Z |
| 20261219T044925Z-2cb619e8 | transcribe | C | snr0-pr | whisper.cpp/ggml-medium-q5_0 | ok | 9721bcfdd9a5 | 19fea4b380c3 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T04:46:59Z |
| 20261219T041836Z-5cd87014 | transcribe | C | snr0-pr | whisper.cpp/ggml-small-q5_1 | ok | 9721bcfdd9a5 | ae85e4a935d7 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T04:17:50Z |
| 20261219T165938Z-ec562552 | transcribe | C | snr0-pr | whisper.cpp/ggml-small-q5_1 | ok | 9721bcfdd9a5 | ae85e4a935d7 | 0d74a99a58ca | b7a2dd5b489f | 2026-12-19T16:58:48Z |
| 20261219T040813Z-9863af34 | transcribe | C | snr10-pr | whisper.cpp/ggml-base-q5_1 | ok | 1920d7353a02 | 422f1ae452ad | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T04:07:59Z |
| 20261219T093107Z-aeb1ea87 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3 | ok | 1920d7353a02 | 64d182b440b9 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T09:23:49Z |
| 20261219T071814Z-50d6a625 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | 1920d7353a02 | d75795ecff3f | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T07:12:13Z |
| 20261219T081457Z-3ab3c2c4 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-turbo | ok | 1920d7353a02 | 1fc70f774d38 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T08:11:02Z |
| 20261219T053637Z-f5273e39 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 1920d7353a02 | 394221709cd5 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T05:31:43Z |
| 20261219T061834Z-fc97795f | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 1920d7353a02 | 317eb69c1167 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T06:15:36Z |
| 20261219T045150Z-0d9678cc | transcribe | C | snr10-pr | whisper.cpp/ggml-medium-q5_0 | ok | 1920d7353a02 | 19fea4b380c3 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T04:49:27Z |
| 20261219T041928Z-46200ad1 | transcribe | C | snr10-pr | whisper.cpp/ggml-small-q5_1 | ok | 1920d7353a02 | ae85e4a935d7 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T04:18:37Z |
| 20261219T170027Z-4938b94e | transcribe | C | snr10-pr | whisper.cpp/ggml-small-q5_1 | ok | 1920d7353a02 | ae85e4a935d7 | 42019db11135 | b7a2dd5b489f | 2026-12-19T16:59:39Z |
| 20261219T040828Z-cf133092 | transcribe | C | snr20-pr | whisper.cpp/ggml-base-q5_1 | ok | a8e6f7e15b6b | 422f1ae452ad | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T04:08:14Z |
| 20261219T093602Z-dd199dd7 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3 | ok | a8e6f7e15b6b | 64d182b440b9 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T09:31:18Z |
| 20261219T072348Z-2783b47c | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | a8e6f7e15b6b | d75795ecff3f | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T07:18:18Z |
| 20261219T081856Z-087d2026 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-turbo | ok | a8e6f7e15b6b | 1fc70f774d38 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T08:15:03Z |
| 20261219T054057Z-599a3815 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | a8e6f7e15b6b | 394221709cd5 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T05:36:39Z |
| 20261219T062144Z-7694c5c3 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | a8e6f7e15b6b | 317eb69c1167 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T06:18:37Z |
| 20261219T045405Z-5418e609 | transcribe | C | snr20-pr | whisper.cpp/ggml-medium-q5_0 | ok | a8e6f7e15b6b | 19fea4b380c3 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T04:51:53Z |
| 20261219T042017Z-2570d856 | transcribe | C | snr20-pr | whisper.cpp/ggml-small-q5_1 | ok | a8e6f7e15b6b | ae85e4a935d7 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T04:19:29Z |
| 20261219T170116Z-e0375e13 | transcribe | C | snr20-pr | whisper.cpp/ggml-small-q5_1 | ok | a8e6f7e15b6b | ae85e4a935d7 | 155e0b783dea | b7a2dd5b489f | 2026-12-19T17:00:29Z |
| 20261219T040843Z-bbdadf30 | transcribe | C | snr5-pr | whisper.cpp/ggml-base-q5_1 | ok | 485ec7bc2991 | 422f1ae452ad | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T04:08:29Z |
| 20261219T094314Z-e4674fd2 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3 | ok | 485ec7bc2991 | 64d182b440b9 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T09:36:13Z |
| 20261219T072920Z-a8c2867e | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | 485ec7bc2991 | d75795ecff3f | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T07:23:52Z |
| 20261219T082256Z-45c93584 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-turbo | ok | 485ec7bc2991 | 1fc70f774d38 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T08:19:02Z |
| 20261219T054501Z-db3133d9 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 485ec7bc2991 | 394221709cd5 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T05:40:59Z |
| 20261219T062500Z-19fe3858 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 485ec7bc2991 | 317eb69c1167 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T06:21:47Z |
| 20261219T045620Z-47815b66 | transcribe | C | snr5-pr | whisper.cpp/ggml-medium-q5_0 | ok | 485ec7bc2991 | 19fea4b380c3 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T04:54:07Z |
| 20261219T042336Z-af80a112 | transcribe | C | snr5-pr | whisper.cpp/ggml-small-q5_1 | ok | 485ec7bc2991 | ae85e4a935d7 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T04:20:18Z |
| 20261219T170204Z-b1c4950f | transcribe | C | snr5-pr | whisper.cpp/ggml-small-q5_1 | ok | 485ec7bc2991 | ae85e4a935d7 | 892c85543039 | b7a2dd5b489f | 2026-12-19T17:01:17Z |
| 20261219T040859Z-6a6e7c04 | transcribe | D | clean-cl | whisper.cpp/ggml-base-q5_1 | ok | 0f1e22a457fd | 422f1ae452ad | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T04:08:44Z |
| 20261219T094937Z-7c60b6ec | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3 | ok | 0f1e22a457fd | 64d182b440b9 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T09:43:25Z |
| 20261219T073447Z-c49c450c | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-q5_0 | ok | 0f1e22a457fd | d75795ecff3f | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T07:29:24Z |
| 20261219T082733Z-0852668d | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-turbo | ok | 0f1e22a457fd | 1fc70f774d38 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T08:23:02Z |
| 20261219T055015Z-55a01293 | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 0f1e22a457fd | 394221709cd5 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T05:45:04Z |
| 20261219T062825Z-6b252b40 | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 0f1e22a457fd | 317eb69c1167 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T06:25:03Z |
| 20261219T045848Z-0018890b | transcribe | D | clean-cl | whisper.cpp/ggml-medium-q5_0 | ok | 0f1e22a457fd | 19fea4b380c3 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T04:56:22Z |
| 20261219T042707Z-976ae6e5 | transcribe | D | clean-cl | whisper.cpp/ggml-small-q5_1 | ok | 0f1e22a457fd | ae85e4a935d7 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T04:23:38Z |
| 20261219T170256Z-d6a64e6c | transcribe | D | clean-cl | whisper.cpp/ggml-small-q5_1 | ok | 0f1e22a457fd | ae85e4a935d7 | 08b9f3d276cb | b7a2dd5b489f | 2026-12-19T17:02:05Z |
| 20261219T040913Z-a10eb0d5 | transcribe | D | clean-pr | whisper.cpp/ggml-base-q5_1 | ok | afdc31171989 | 422f1ae452ad | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T04:08:59Z |
| 20261219T095752Z-3a7042e5 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3 | ok | afdc31171989 | 64d182b440b9 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T09:49:48Z |
| 20261219T074045Z-2800d7d8 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | afdc31171989 | d75795ecff3f | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T07:34:51Z |
| 20261219T083125Z-e48960ec | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-turbo | ok | afdc31171989 | 1fc70f774d38 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T08:27:39Z |
| 20261219T055437Z-9370ba61 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | afdc31171989 | 394221709cd5 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T05:50:17Z |
| 20261219T063130Z-81cf0ef6 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | afdc31171989 | 317eb69c1167 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T06:28:28Z |
| 20261219T050116Z-28daf816 | transcribe | D | clean-pr | whisper.cpp/ggml-medium-q5_0 | ok | afdc31171989 | 19fea4b380c3 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T04:58:50Z |
| 20261219T043005Z-f2e518a4 | transcribe | D | clean-pr | whisper.cpp/ggml-small-q5_1 | ok | afdc31171989 | ae85e4a935d7 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T04:27:09Z |
| 20261219T170347Z-7240b9bf | transcribe | D | clean-pr | whisper.cpp/ggml-small-q5_1 | ok | afdc31171989 | ae85e4a935d7 | 25a10c073c46 | b7a2dd5b489f | 2026-12-19T17:02:58Z |


## Resume and extension commands

```sh
cmake -S . -B build -DTINTO_BUILD_BENCH=ON -DTINTO_WITH_WHISPER=ON -DTINTO_WITH_DIARIZATION=ON
cmake --build build -j
tools/bench/scripts/prepare-tier-b.sh ~/tinto-bench-data/mtedx-es/extracted "$SCRATCH/tiers"
BENCH_RUN=build/tools/bench/bench-run tools/bench/scripts/run-all.sh "$SCRATCH/tiers" "$SCRATCH/results"
VARIANT=split BENCH_RUN=build/tools/bench/bench-run tools/bench/scripts/run-all.sh "$SCRATCH/tiers" "$SCRATCH/results" --only-tier B
EXCL='dominated on every whole-recording tier already run (A, C, D): pooled WER 70-78% against about 3% for the best, slowest RTF; eliminated early by the maintainer (2026-12-19), not run on tier B or in the split variant'
build/tools/bench/bench-report --results-dir "$SCRATCH/results" --machine m-e5f9762bbc0c --variant whole \
  --catalog tools/bench/candidates.tsv --diarize-catalog tools/bench/candidates/diarization.tsv \
  --run-log "$SCRATCH/results/run-log.txt" \
  --exclude-model "whisper.cpp/ggml-large-v3=$EXCL" --exclude-model "whisper.cpp/ggml-large-v3-q5_0=$EXCL"
```

Tier A cannot be re-run, and its silver column cannot be regenerated: the private recording and its reference were deleted at T18, the tier A inputs in `$SCRATCH/tiers` are dangling symlinks, and only the immutable run records remain. Add `--silver-reference FILE` only when such a recording exists.

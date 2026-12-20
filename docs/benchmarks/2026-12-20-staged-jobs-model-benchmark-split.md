# Model benchmark: pause-split variant on tier B (staged jobs, T16/T18)

Companion to [`2026-12-20-staged-jobs-model-benchmark.md`](2026-12-20-staged-jobs-model-benchmark.md), which holds the method, the
machine, the sources, the exclusions and the limits (read its "Reading the results (limits)" first; they apply here too). This file
holds numbers and identifiers only: no audio, no transcript text and no reference text.

Variant: `bench-run whisper ... --split-sec 20`: consecutive chunks cut at the quietest 200 ms of the last 40% of each chunk
(an approximate energy-based pause split, not a voice-activity detector), decoded one by one. It bounds a greedy-decoder repetition
loop to one chunk; it does not reproduce the product's VAD gate. It was run on **tier B only** (6 mTEDx excerpts, 1027 s, English-term
share 2.28%), for the six models that stayed in the selection; there are no split runs on tiers C and D. The two excluded models
(`large-v3` f16 and `large-v3-q5_0`, maintainer decision 2026-12-19, dominated on tiers A, C and D) were not run in this variant. Their high pooled WER comes from greedy-decoder repetition loops without temperature fallback, not from a measured quality ranking; see the main report.

Status: final for this plan under the limits of the main report (6 excerpts, one run each, greedy decoder, no DER reference, no CUDA or microphone test, no `clip_url`), not release-quality evidence. "Pooled" means the mean of the per-tier means, as defined in the main report.

Result: **`whisper.cpp/ggml-medium-q5_0`** (rule `best-quality`, tier B WER 7.88%, RTF 0.982), the same pick as the whole variant
(tiers B+C: 5.00%). `turbo` f16 and `turbo-q8_0` follow at 8.88%. Splitting lowers the failures of the weakest model on tier B
(`base-q5_1` 21.07% instead of 39.57%) but does not change the order of the leaders; medium is slightly worse split than whole
on tier B (7.88% against 7.09%), and the RTFs here are higher (cause not investigated). A selection on 6 excerpts and
one run each is weak evidence; the English-term error is not measurable on tier B (see the limits of the main report). Diarization is not
split-dependent and is reported once, in the main report.

The tables below are the unedited output of `bench-report --variant split` (same machine, exclusions and flags as the main report).

---

### Machine

- CPU: 12th Gen Intel(R) Core(TM) i5-12450H (12 threads), RAM 7 GB
- GPU: present, name not detected, VRAM 4096 MB; accelerator detected by tinto init: cuda
- Accelerator actually used by the benchmark runs: cpu
- The GPU was detected but not used: the engine in these runs is a CPU-only build, so the VRAM column is not a GPU measurement.

## Transcription results

### Tier B (public reference)

| Model | Condition | Runs | Status | WER | English-term error | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | talk-Bk_ee1E7Vfg | 1 | ok | 16.21% | - | 0.199 | 220 | 0 | 0.12 | 57 | 20261220T054146Z-143fac86 |
| whisper.cpp/ggml-large-v3-turbo | talk-Bk_ee1E7Vfg | 1 | ok | 2.24% | - | 1.085 | 1764 | 0 | 1.10 | 1549 | 20261220T064908Z-2efb6952 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-Bk_ee1E7Vfg | 1 | ok | 2.74% | - | 1.191 | 762 | 0 | 0.37 | 547 | 20261220T061146Z-389ef6aa |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-Bk_ee1E7Vfg | 1 | ok | 2.24% | - | 0.824 | 1046 | 0 | 0.71 | 834 | 20261220T063231Z-87ed7914 |
| whisper.cpp/ggml-medium-q5_0 | talk-Bk_ee1E7Vfg | 1 | ok | 3.74% | - | 0.992 | 850 | 0 | 0.61 | 514 | 20261220T055349Z-7867a9eb |
| whisper.cpp/ggml-small-q5_1 | talk-Bk_ee1E7Vfg | 1 | ok | 6.48% | - | 0.464 | 487 | 0 | 0.19 | 181 | 20261220T054459Z-0e17ce42 |
| whisper.cpp/ggml-base-q5_1 | talk-KMyOdy1DtKQ | 1 | ok | 19.35% | - | 0.140 | 221 | 0 | 0.11 | 57 | 20261220T054234Z-dca0e135 |
| whisper.cpp/ggml-large-v3-turbo | talk-KMyOdy1DtKQ | 1 | ok | 21.94% | - | 1.210 | 1831 | 0 | 1.13 | 1549 | 20261220T065501Z-f886c839 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-KMyOdy1DtKQ | 1 | ok | 30.32% | - | 1.522 | 829 | 0 | 0.38 | 547 | 20261220T061839Z-46b85cc2 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-KMyOdy1DtKQ | 1 | ok | 21.94% | - | 0.950 | 1114 | 0 | 0.55 | 834 | 20261220T063704Z-3f717f8e |
| whisper.cpp/ggml-medium-q5_0 | talk-KMyOdy1DtKQ | 1 | ok | 14.19% | - | 0.894 | 1143 | 0 | 0.42 | 514 | 20261220T055819Z-07f8b110 |
| whisper.cpp/ggml-small-q5_1 | talk-KMyOdy1DtKQ | 1 | ok | 14.84% | - | 0.440 | 489 | 0 | 0.18 | 181 | 20261220T054714Z-19cc1624 |
| whisper.cpp/ggml-base-q5_1 | talk-QLZ71ArOIjo | 1 | ok | 23.31% | - | 0.071 | 176 | 0 | 0.12 | 57 | 20261220T054249Z-8d0e0386 |
| whisper.cpp/ggml-large-v3-turbo | talk-QLZ71ArOIjo | 1 | ok | 10.90% | - | 1.219 | 1760 | 0 | 1.07 | 1549 | 20261220T065902Z-3be18d64 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-QLZ71ArOIjo | 1 | ok | 10.90% | - | 1.259 | 759 | 0 | 0.41 | 547 | 20261220T062243Z-db9650ed |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-QLZ71ArOIjo | 1 | ok | 10.90% | - | 0.904 | 1045 | 0 | 0.60 | 834 | 20261220T064002Z-d7171a0f |
| whisper.cpp/ggml-medium-q5_0 | talk-QLZ71ArOIjo | 1 | ok | 13.16% | - | 0.925 | 849 | 0 | 0.39 | 514 | 20261220T060119Z-13b6a0a8 |
| whisper.cpp/ggml-small-q5_1 | talk-QLZ71ArOIjo | 1 | ok | 13.91% | - | 0.395 | 371 | 0 | 0.18 | 181 | 20261220T054832Z-4255b7d1 |
| whisper.cpp/ggml-base-q5_1 | talk-StB-qZ6lLLE | 1 | ok | 13.57% | - | 0.095 | 177 | 0 | 0.12 | 57 | 20261220T054305Z-8fc046dd |
| whisper.cpp/ggml-large-v3-turbo | talk-StB-qZ6lLLE | 1 | ok | 7.76% | - | 1.242 | 1761 | 0 | 1.09 | 1549 | 20261220T070223Z-eb8d27f4 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-StB-qZ6lLLE | 1 | ok | 7.48% | - | 1.286 | 760 | 0 | 0.37 | 547 | 20261220T062606Z-6ddc4ef6 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-StB-qZ6lLLE | 1 | ok | 7.76% | - | 1.007 | 1046 | 0 | 0.60 | 834 | 20261220T064243Z-e712bee6 |
| whisper.cpp/ggml-medium-q5_0 | talk-StB-qZ6lLLE | 1 | ok | 6.65% | - | 1.124 | 850 | 0 | 0.40 | 514 | 20261220T060418Z-a976cfab |
| whisper.cpp/ggml-small-q5_1 | talk-StB-qZ6lLLE | 1 | ok | 10.25% | - | 0.295 | 372 | 0 | 0.18 | 181 | 20261220T054921Z-fafb7fb9 |
| whisper.cpp/ggml-base-q5_1 | talk-XWxEXq1Vlp8 | 1 | ok | 48.45% | - | 0.089 | 220 | 0 | 0.12 | 57 | 20261220T054325Z-791c3fd8 |
| whisper.cpp/ggml-large-v3-turbo | talk-XWxEXq1Vlp8 | 1 | ok | 7.22% | - | 1.089 | 1824 | 0 | 0.99 | 1549 | 20261220T070551Z-7b6511cf |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-XWxEXq1Vlp8 | 1 | ok | 7.22% | - | 1.151 | 823 | 0 | 0.40 | 547 | 20261220T062942Z-dd9a5985 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-XWxEXq1Vlp8 | 1 | ok | 7.22% | - | 0.849 | 1109 | 0 | 0.61 | 834 | 20261220T064524Z-7059bdfe |
| whisper.cpp/ggml-medium-q5_0 | talk-XWxEXq1Vlp8 | 1 | ok | 7.22% | - | 1.107 | 1143 | 0 | 0.41 | 514 | 20261220T060746Z-7039daa4 |
| whisper.cpp/ggml-small-q5_1 | talk-XWxEXq1Vlp8 | 1 | ok | 21.65% | - | 0.350 | 480 | 0 | 0.17 | 181 | 20261220T055028Z-5e8da9d4 |
| whisper.cpp/ggml-base-q5_1 | talk-fwbdRtVelzY | 1 | ok | 5.53% | - | 0.159 | 174 | 0 | 0.11 | 57 | 20261220T054205Z-66af7778 |
| whisper.cpp/ggml-large-v3-turbo | talk-fwbdRtVelzY | 1 | ok | 3.23% | - | 0.966 | 1758 | 0 | 1.05 | 1549 | 20261220T065102Z-2e12a291 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | talk-fwbdRtVelzY | 1 | ok | 2.30% | - | 1.053 | 757 | 0 | 0.37 | 547 | 20261220T061346Z-8c245142 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | talk-fwbdRtVelzY | 1 | ok | 3.23% | - | 0.740 | 1043 | 0 | 0.61 | 834 | 20261220T063358Z-cfea6a0d |
| whisper.cpp/ggml-medium-q5_0 | talk-fwbdRtVelzY | 1 | ok | 2.30% | - | 0.848 | 847 | 0 | 0.42 | 514 | 20261220T055525Z-fff5d26d |
| whisper.cpp/ggml-small-q5_1 | talk-fwbdRtVelzY | 1 | ok | 3.23% | - | 0.407 | 369 | 0 | 0.18 | 181 | 20261220T054547Z-74b8f248 |

## Selection

Rule (D9, Q6): among models that fit, the best WER; then the fastest among those within 5% relative WER of the best; ties go to the smaller model. No RTF gate.

### Transcription pick (tier B)

| Model | Status | Pooled WER | WER tier B | Pooled RTF | Size MB |
|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | ok | 21.07% | 21.07% | 0.125 | 57 |
| whisper.cpp/ggml-large-v3-turbo | ok | 8.88% | 8.88% | 1.135 | 1549 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 10.16% | 10.16% | 1.244 | 547 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 8.88% | 8.88% | 0.879 | 834 |
| whisper.cpp/ggml-medium-q5_0 **(pick)** | ok | 7.88% | 7.88% | 0.982 | 514 |
| whisper.cpp/ggml-small-q5_1 | ok | 11.73% | 11.73% | 0.392 | 181 |

Pick: **whisper.cpp/ggml-medium-q5_0**, chosen by rule `best-quality`, decided on tier B.

### Excluded models (early elimination)

These models are left out of the pick on purpose. The reason is the maintainer's; the numbers are what the records show on the tiers they were measured on (their rows stay in the tier tables, marked excluded). Any other model that lacks a condition is still refused as incomplete.

| Model | Reason | Tiers measured | Pooled WER there | Runs |
|---|---|---|---|---|
| whisper.cpp/ggml-large-v3 | dominated on every whole-recording tier already run (A, C, D): pooled WER 70-78% against about 3% for the best, slowest RTF; eliminated early by the maintainer (2026-12-19), not run on tier B or in the split variant | none | - | 0 |
| whisper.cpp/ggml-large-v3-q5_0 | dominated on every whole-recording tier already run (A, C, D): pooled WER 70-78% against about 3% for the best, slowest RTF; eliminated early by the maintainer (2026-12-19), not run on tier B or in the split variant | none | - | 0 |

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

The tables and picks above use the **split** variant (pause-aligned chunks decoded one by one).

Runs superseded by a later run tagged `rerun` (kept on disk, excluded from the tables and picks): 20261219T041836Z-5cd87014, 20261219T041928Z-46200ad1, 20261219T042017Z-2570d856, 20261219T042336Z-af80a112, 20261219T042707Z-976ae6e5, 20261219T043005Z-f2e518a4.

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


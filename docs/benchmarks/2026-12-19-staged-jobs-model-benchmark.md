# Model benchmark: first full runs on this PC (staged jobs, T16)

Status: **provisional**. Tier B (mTEDx, Spanish talks with English terms) is not available yet, so the pick below is
decided on tiers D and C and labelled as such. Plan: `odd/pipeline/staged-jobs/` (T16, D6-D12, Q6).
Run date: 2026-12-19 (UTC). This file holds numbers and identifiers only: no audio, no transcript text and no reference
text. The immutable run records stay out of git (`tools/bench/results/`).

## Machine and engine

- 12th Gen Intel Core i5-12450H, 12 threads, 7 GB RAM (WSL2), RTX 3050 Laptop GPU with 4 GB VRAM reported by `nvidia-smi`.
- **CPU-only build.** whisper.cpp was built without CUDA, so every run used the CPU (`accel_used = cpu`); the GPU was
  never loaded and the VRAM column is 0 (one 8 MB reading is sampling noise). The reference machine is native Windows 11 (Q7);
  these WSL numbers are the secondary run, and RTF and RAM here do not transfer to a GPU build.
- Engine: the product's own transcriber (`MakeWhisperTranscriber`, language `es`, greedy sampling, 12 threads) and the
  product's `AnalyzeSpeakers` for diarization. The weights are checked against `~/tinto-weights/MANIFEST.json`.
- The mTEDx download was still running in the background (disk and network activity only); no other CPU-heavy job ran
  during the timed runs, except two short low-priority builds and test runs of the report tool while the medium and
  turbo-q5 models were running, which may have added a little noise to those RTFs.

## Method

- Runner: `bench-run` (see `tools/bench/README.md`), driven by `tools/bench/scripts/run-all.sh`, sequentially, resumable.
  Candidates: every eligible Whisper variant whose weights exist (ggml-base-q5_1, small-q5_1, medium-q5_0, large-v3 f16 and
  q5_0, large-v3-turbo f16, q5_0 and q8_0) plus the sherpa-onnx diarization baseline. Candidates that are not ONNX or ggml
  are listed at the end as not-eligible (D10, Q9). No candidate failed the fit gate on this machine.
- Scoring: WER with the fixed `norm-v1` normalization (case and accents folded, `ñ` kept, numerals not converted);
  English-term error rate only where the reference contains lexicon terms; RTF excludes model load; peak RAM is the sampled
  process resident set. Tier A items run 3 times and the table shows the median RTF; tiers C and D run once.
- **Tier A** (silver, D8): one private real recording, 552.74 s, with an approximate reference taken as is. Its WER is
  agreement with a strong external model, not ground truth, and it never decides a pick or mixes with other tiers.
- **Tier D** (accent controls): deterministic subsets of OpenSLR SLR74 (Puerto Rican, female) and SLR71 (Chilean, female),
  CC BY-SA 4.0. Utterance ids sorted, every 4th taken until about 300 s, concatenated, with the corpus `line_index` text as
  reference (53 and 60 utterances).
- **Tier C** (noisy controls): the Puerto Rican set mixed with DEMAND cafeteria noise (PCAFETER, channel 1; CC BY-SA 3.0 per
  the record text) at 20, 10, 5 and 0 dB SNR with seed 42 (`tools/data/noise_mix`).
- **Selection** (Q6, D9): among models that fit, best WER; then the fastest among those within 5% relative WER of the best;
  ties go to the smaller model; no RTF gate. A pick is computed on the deciding tiers only: each deciding tier counts
  equally (mean of its conditions), tiers are not pooled into one pile of utterances, and a silver tier is refused.
- Sources and licences: OpenSLR SLR71 and SLR74 (CC BY-SA 4.0), DEMAND (zenodo 1227121), local scoring only, never
  redistributed (`tools/data/licences.tsv`). Weights: Whisper (MIT) ggml conversions from the local `~/tinto-weights` store.

## Reading the results (limits)

1. **Tiers C and D are dominated by decoder failures, not by model quality.** Each item is about 300 s of concatenated read
   sentences with no pauses. Several runs show WER above 100% (for example large-v3 on snr0, large-v3-q5_0 on snr20) because
   the greedy decoder fell into repetition loops (inserted words), and the turbo variants sit at about 43% WER on several conditions with about 30% more words than the reference (repeated sentences). Models of the same family flip between 1% and 44% WER on neighbouring
   conditions. The `ggml-medium-q5_0` pick is therefore the **least failure-prone model in this particular setup**, not
   proven to be the most accurate; one run per condition is too few to separate luck from quality.
2. These failures are properties of how the product transcriber is driven (greedy decoding, no temperature fallback,
   previous-text conditioning) on long stitched input. Tier B (real talks) and a per-utterance or VAD-gated variant of tiers
   C and D should be run before the pick is used (T17). Resume commands are at the end of this file.
3. Tier A (real recording) is the most realistic input and shows a different order (best silver agreement: turbo-q5_0
   28.76%, then turbo f16 31.77%, turbo-q8_0 32.02%, medium-q5_0 32.42%), but it is approximate and never decides.
4. Diarization: the baseline output 37 speakers over the full recording (automatic speaker count over-clusters, as
   documented). No speaker-turn reference exists, so DER was not measured; the pick rests on fit and speed only.
5. CPU-only on WSL, one machine, English-term error is only meaningful on tier A (the other references have no lexicon terms).

### Machine (as detected)

- CPU: 12th Gen Intel(R) Core(TM) i5-12450H (12 threads), RAM 7 GB
- GPU: present, name not detected, VRAM 4096 MB; accelerator detected by tinto init: cuda
- Accelerator actually used by the benchmark runs: cpu
- The GPU was detected but not used: the engine in these runs is a CPU-only build, so the VRAM column is not a GPU measurement.

## Transcription results

### Tier A (silver reference, WER is approximate)

| Model | Condition | Runs | Status | WER | English-term error | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | real | 3 | ok | 49.57% | 0.00% | 0.126 | 342 | 0 | 0.12 | 57 | 20261219T040549Z-aadeb04e, 20261219T040700Z-975a58e9, 20261219T040743Z-b770f141 |
| whisper.cpp/ggml-large-v3 | real | 3 | ok | 34.42% | 0.00% | 1.642 | 4065 | 0 | 2.36 | 2952 | 20261219T084700Z-ee527d4a, 20261219T090222Z-2827a3ef, 20261219T091741Z-65147b86 |
| whisper.cpp/ggml-large-v3-q5_0 | real | 3 | ok | 39.97% | 0.00% | 1.209 | 2146 | 0 | 0.72 | 1031 | 20261219T064244Z-7e160b9e, 20261219T065356Z-f33c9721, 20261219T070512Z-bd2b3dc5 |
| whisper.cpp/ggml-large-v3-turbo | real | 3 | ok | 31.77% | 0.00% | 0.934 | 1963 | 0 | 0.90 | 1549 | 20261219T074929Z-e9c3ac28, 20261219T075810Z-a792a6cb, 20261219T080655Z-f4a7a22c |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | real | 3 | ok | 28.76% | 0.00% | 0.930 | 961 | 0 | 0.35 | 547 | 20261219T050947Z-03e0af89, 20261219T051824Z-4cc76dbb, 20261219T052702Z-6489e04b |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | real | 3 | ok | 32.02% | 20.00% | 0.633 | 1247 | 0 | 0.53 | 834 | 20261219T060034Z-f57c5801, 20261219T060627Z-c16f0796, 20261219T061222Z-9fbce790 |
| whisper.cpp/ggml-medium-q5_0 | real | 3 | ok | 32.42% | 0.00% | 0.609 | 1269 | 0 | 0.43 | 514 | 20261219T043619Z-b253a046, 20261219T044117Z-8766e96e, 20261219T044657Z-3a68e142 |
| whisper.cpp/ggml-small-q5_1 | real | 3 | ok | 37.77% | 0.00% | 0.322 | 610 | 0 | 0.19 | 181 | 20261219T041103Z-78634aa8, 20261219T041402Z-1d1e99e6, 20261219T041749Z-9dcd5119 |

### Tier C (public reference)

| Model | Condition | Runs | Status | WER | English-term error | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | snr0-pr | 1 | ok | 24.75% | - | 0.048 | 281 | 0 | 0.12 | 57 | 20261219T040758Z-8a2b52d4 |
| whisper.cpp/ggml-large-v3 | snr0-pr | 1 | ok | 202.75% | - | 1.136 | 3555 | 0 | 2.51 | 2952 | 20261219T092338Z-bf48fb9d |
| whisper.cpp/ggml-large-v3-q5_0 | snr0-pr | 1 | ok | 31.24% | - | 1.364 | 2118 | 0 | 0.72 | 1031 | 20261219T071209Z-537816d4 |
| whisper.cpp/ggml-large-v3-turbo | snr0-pr | 1 | ok | 44.20% | - | 0.774 | 1871 | 0 | 0.85 | 1549 | 20261219T081056Z-914d8f9f |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | snr0-pr | 1 | ok | 3.54% | - | 0.910 | 869 | 0 | 0.37 | 547 | 20261219T053140Z-0e18ffe2 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | snr0-pr | 1 | ok | 91.55% | - | 0.619 | 1219 | 0 | 0.51 | 834 | 20261219T061533Z-f24dfb4b |
| whisper.cpp/ggml-medium-q5_0 | snr0-pr | 1 | ok | 5.50% | - | 0.481 | 954 | 0 | 0.64 | 514 | 20261219T044925Z-2cb619e8 |
| whisper.cpp/ggml-small-q5_1 | snr0-pr | 1 | ok | 10.61% | - | 0.150 | 475 | 0 | 0.20 | 181 | 20261219T041836Z-5cd87014 |
| whisper.cpp/ggml-base-q5_1 | snr10-pr | 1 | ok | 15.32% | - | 0.046 | 281 | 0 | 0.12 | 57 | 20261219T040813Z-9863af34 |
| whisper.cpp/ggml-large-v3 | snr10-pr | 1 | ok | 34.58% | - | 1.440 | 4036 | 0 | 2.80 | 2952 | 20261219T093107Z-aeb1ea87 |
| whisper.cpp/ggml-large-v3-q5_0 | snr10-pr | 1 | ok | 94.89% | - | 1.189 | 2118 | 0 | 0.76 | 1031 | 20261219T071814Z-50d6a625 |
| whisper.cpp/ggml-large-v3-turbo | snr10-pr | 1 | ok | 43.22% | - | 0.773 | 1871 | 0 | 0.87 | 1549 | 20261219T081457Z-3ab3c2c4 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | snr10-pr | 1 | ok | 2.75% | - | 0.971 | 933 | 0 | 0.36 | 547 | 20261219T053637Z-f5273e39 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | snr10-pr | 1 | ok | 42.83% | - | 0.588 | 1156 | 0 | 0.52 | 834 | 20261219T061834Z-fc97795f |
| whisper.cpp/ggml-medium-q5_0 | snr10-pr | 1 | ok | 1.96% | - | 0.472 | 954 | 0 | 0.38 | 514 | 20261219T045150Z-0d9678cc |
| whisper.cpp/ggml-small-q5_1 | snr10-pr | 1 | ok | 6.09% | - | 0.166 | 475 | 0 | 0.19 | 181 | 20261219T041928Z-46200ad1 |
| whisper.cpp/ggml-base-q5_1 | snr20-pr | 1 | ok | 12.97% | - | 0.046 | 281 | 0 | 0.12 | 57 | 20261219T040828Z-cf133092 |
| whisper.cpp/ggml-large-v3 | snr20-pr | 1 | ok | 67.19% | - | 0.929 | 4038 | 0 | 2.51 | 2952 | 20261219T093602Z-dd199dd7 |
| whisper.cpp/ggml-large-v3-q5_0 | snr20-pr | 1 | ok | 173.08% | - | 1.090 | 1634 | 0 | 0.94 | 1031 | 20261219T072348Z-2783b47c |
| whisper.cpp/ggml-large-v3-turbo | snr20-pr | 1 | ok | 42.63% | - | 0.769 | 1871 | 0 | 1.19 | 1549 | 20261219T081856Z-087d2026 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | snr20-pr | 1 | ok | 42.63% | - | 0.851 | 869 | 0 | 0.36 | 547 | 20261219T054057Z-599a3815 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | snr20-pr | 1 | ok | 43.81% | - | 0.613 | 1156 | 0 | 0.53 | 834 | 20261219T062144Z-7694c5c3 |
| whisper.cpp/ggml-medium-q5_0 | snr20-pr | 1 | ok | 1.77% | - | 0.437 | 954 | 0 | 0.38 | 514 | 20261219T045405Z-5418e609 |
| whisper.cpp/ggml-small-q5_1 | snr20-pr | 1 | ok | 5.89% | - | 0.159 | 475 | 0 | 0.22 | 181 | 20261219T042017Z-2570d856 |
| whisper.cpp/ggml-base-q5_1 | snr5-pr | 1 | ok | 16.90% | - | 0.048 | 281 | 0 | 0.12 | 57 | 20261219T040843Z-bbdadf30 |
| whisper.cpp/ggml-large-v3 | snr5-pr | 1 | ok | 115.13% | - | 1.384 | 4038 | 8 | 2.26 | 2952 | 20261219T094314Z-e4674fd2 |
| whisper.cpp/ggml-large-v3-q5_0 | snr5-pr | 1 | ok | 116.70% | - | 1.082 | 2118 | 0 | 0.77 | 1031 | 20261219T072920Z-a8c2867e |
| whisper.cpp/ggml-large-v3-turbo | snr5-pr | 1 | ok | 43.42% | - | 0.771 | 1871 | 0 | 0.84 | 1549 | 20261219T082256Z-45c93584 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | snr5-pr | 1 | ok | 44.01% | - | 0.801 | 869 | 0 | 0.34 | 547 | 20261219T054501Z-db3133d9 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | snr5-pr | 1 | ok | 2.75% | - | 0.637 | 1220 | 0 | 0.54 | 834 | 20261219T062500Z-19fe3858 |
| whisper.cpp/ggml-medium-q5_0 | snr5-pr | 1 | ok | 2.36% | - | 0.436 | 955 | 0 | 0.39 | 514 | 20261219T045620Z-47815b66 |
| whisper.cpp/ggml-small-q5_1 | snr5-pr | 1 | ok | 6.09% | - | 0.655 | 475 | 0 | 0.19 | 181 | 20261219T042336Z-af80a112 |

### Tier D (public reference)

| Model | Condition | Runs | Status | WER | English-term error | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | clean-cl | 1 | ok | 17.34% | - | 0.047 | 281 | 0 | 0.12 | 57 | 20261219T040859Z-6a6e7c04 |
| whisper.cpp/ggml-large-v3 | clean-cl | 1 | ok | 26.09% | - | 1.222 | 4039 | 0 | 2.35 | 2952 | 20261219T094937Z-7c60b6ec |
| whisper.cpp/ggml-large-v3-q5_0 | clean-cl | 1 | ok | 70.44% | - | 1.062 | 2118 | 0 | 0.72 | 1031 | 20261219T073447Z-c49c450c |
| whisper.cpp/ggml-large-v3-turbo | clean-cl | 1 | ok | 1.09% | - | 0.893 | 1871 | 0 | 0.86 | 1549 | 20261219T082733Z-0852668d |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | clean-cl | 1 | ok | 1.09% | - | 1.026 | 869 | 0 | 0.35 | 547 | 20261219T055015Z-55a01293 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | clean-cl | 1 | ok | 1.09% | - | 0.663 | 1156 | 0 | 0.50 | 834 | 20261219T062825Z-6b252b40 |
| whisper.cpp/ggml-medium-q5_0 | clean-cl | 1 | ok | 4.93% | - | 0.481 | 954 | 0 | 0.39 | 514 | 20261219T045848Z-0018890b |
| whisper.cpp/ggml-small-q5_1 | clean-cl | 1 | ok | 6.20% | - | 0.691 | 472 | 0 | 0.27 | 181 | 20261219T042707Z-976ae6e5 |
| whisper.cpp/ggml-base-q5_1 | clean-pr | 1 | ok | 14.34% | - | 0.047 | 281 | 0 | 0.12 | 57 | 20261219T040913Z-a10eb0d5 |
| whisper.cpp/ggml-large-v3 | clean-pr | 1 | ok | 45.58% | - | 1.593 | 4036 | 0 | 2.33 | 2952 | 20261219T095752Z-3a7042e5 |
| whisper.cpp/ggml-large-v3-q5_0 | clean-pr | 1 | ok | 31.63% | - | 1.170 | 2118 | 0 | 0.70 | 1031 | 20261219T074045Z-2800d7d8 |
| whisper.cpp/ggml-large-v3-turbo | clean-pr | 1 | ok | 0.59% | - | 0.747 | 1871 | 0 | 0.84 | 1549 | 20261219T083125Z-e48960ec |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | clean-pr | 1 | ok | 0.59% | - | 0.857 | 870 | 0 | 0.35 | 547 | 20261219T055437Z-9370ba61 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | clean-pr | 1 | ok | 0.59% | - | 0.601 | 1156 | 0 | 0.57 | 834 | 20261219T063130Z-81cf0ef6 |
| whisper.cpp/ggml-medium-q5_0 | clean-pr | 1 | ok | 1.38% | - | 0.480 | 954 | 0 | 0.39 | 514 | 20261219T050116Z-28daf816 |
| whisper.cpp/ggml-small-q5_1 | clean-pr | 1 | ok | 5.50% | - | 0.582 | 475 | 0 | 0.37 | 181 | 20261219T043005Z-f2e518a4 |

## Diarization results

### Tier A (recording with no turn reference; no DER)

| Model | Condition | Runs | Status | Speakers found | RTF (median) | Peak RAM MB | Peak VRAM MB | Load s | Size MB | Run IDs |
|---|---|---|---|---|---|---|---|---|---|---|
| sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small | real | 3 | ok | 37 | 0.068 | 410 | 0 | 0.00 | 40 | 20261219T095833Z-ddc570ae, 20261219T095911Z-529ba156, 20261219T095950Z-505ea3a8 |
- sherpa-onnx/sherpa-onnx-pyannote-segmentation-3-0+nemo_en_titanet_small: over the full 552.7 s of audio (3 run(s)) it output 37 speakers; median RTF 0.068, peak RAM 410 MB. No speaker-turn reference exists, so this is speed, memory and speaker count only, not accuracy.


## Selection

Rule (D9, Q6): among models that fit, the best WER; then the fastest among those within 5% relative WER of the best; ties go to the smaller model. No RTF gate.

### Transcription pick (provisional: tiers D+C (tier B not available))

| Model | Status | Pooled WER | WER tier D | WER tier C | Pooled RTF | Size MB |
|---|---|---|---|---|---|---|
| whisper.cpp/ggml-base-q5_1 | ok | 16.66% | 15.84% | 17.49% | 0.047 | 57 |
| whisper.cpp/ggml-large-v3 | ok | 70.37% | 35.84% | 104.91% | 1.315 | 2952 |
| whisper.cpp/ggml-large-v3-q5_0 | ok | 77.51% | 51.03% | 103.98% | 1.149 | 1031 |
| whisper.cpp/ggml-large-v3-turbo | ok | 22.11% | 0.84% | 43.37% | 0.796 | 1549 |
| whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 12.04% | 0.84% | 23.23% | 0.913 | 547 |
| whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 23.04% | 0.84% | 45.24% | 0.623 | 834 |
| whisper.cpp/ggml-medium-q5_0 **(pick)** | ok | 3.02% | 3.15% | 2.90% | 0.469 | 514 |
| whisper.cpp/ggml-small-q5_1 | ok | 6.51% | 5.85% | 7.17% | 0.459 | 181 |

Pick: **whisper.cpp/ggml-medium-q5_0**, chosen by rule `best-quality`, decided on provisional: tiers D+C (tier B not available).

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
| 20261219T040758Z-8a2b52d4 | transcribe | C | snr0-pr | whisper.cpp/ggml-base-q5_1 | ok | 9721bcfdd9a5 | 422f1ae452ad | 875ade4288df | 41f8c6e04a02 | 2026-12-19T04:07:44Z |
| 20261219T092338Z-bf48fb9d | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3 | ok | 9721bcfdd9a5 | 64d182b440b9 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T09:17:52Z |
| 20261219T071209Z-537816d4 | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | 9721bcfdd9a5 | d75795ecff3f | 875ade4288df | 41f8c6e04a02 | 2026-12-19T07:05:16Z |
| 20261219T081056Z-914d8f9f | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-turbo | ok | 9721bcfdd9a5 | 1fc70f774d38 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T08:07:01Z |
| 20261219T053140Z-0e18ffe2 | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 9721bcfdd9a5 | 394221709cd5 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T05:27:05Z |
| 20261219T061533Z-f24dfb4b | transcribe | C | snr0-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 9721bcfdd9a5 | 317eb69c1167 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T06:12:25Z |
| 20261219T044925Z-2cb619e8 | transcribe | C | snr0-pr | whisper.cpp/ggml-medium-q5_0 | ok | 9721bcfdd9a5 | 19fea4b380c3 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T04:46:59Z |
| 20261219T041836Z-5cd87014 | transcribe | C | snr0-pr | whisper.cpp/ggml-small-q5_1 | ok | 9721bcfdd9a5 | ae85e4a935d7 | 875ade4288df | 41f8c6e04a02 | 2026-12-19T04:17:50Z |
| 20261219T040813Z-9863af34 | transcribe | C | snr10-pr | whisper.cpp/ggml-base-q5_1 | ok | 1920d7353a02 | 422f1ae452ad | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T04:07:59Z |
| 20261219T093107Z-aeb1ea87 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3 | ok | 1920d7353a02 | 64d182b440b9 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T09:23:49Z |
| 20261219T071814Z-50d6a625 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | 1920d7353a02 | d75795ecff3f | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T07:12:13Z |
| 20261219T081457Z-3ab3c2c4 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-turbo | ok | 1920d7353a02 | 1fc70f774d38 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T08:11:02Z |
| 20261219T053637Z-f5273e39 | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 1920d7353a02 | 394221709cd5 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T05:31:43Z |
| 20261219T061834Z-fc97795f | transcribe | C | snr10-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 1920d7353a02 | 317eb69c1167 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T06:15:36Z |
| 20261219T045150Z-0d9678cc | transcribe | C | snr10-pr | whisper.cpp/ggml-medium-q5_0 | ok | 1920d7353a02 | 19fea4b380c3 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T04:49:27Z |
| 20261219T041928Z-46200ad1 | transcribe | C | snr10-pr | whisper.cpp/ggml-small-q5_1 | ok | 1920d7353a02 | ae85e4a935d7 | ef0bc0317e02 | 41f8c6e04a02 | 2026-12-19T04:18:37Z |
| 20261219T040828Z-cf133092 | transcribe | C | snr20-pr | whisper.cpp/ggml-base-q5_1 | ok | a8e6f7e15b6b | 422f1ae452ad | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T04:08:14Z |
| 20261219T093602Z-dd199dd7 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3 | ok | a8e6f7e15b6b | 64d182b440b9 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T09:31:18Z |
| 20261219T072348Z-2783b47c | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | a8e6f7e15b6b | d75795ecff3f | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T07:18:18Z |
| 20261219T081856Z-087d2026 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-turbo | ok | a8e6f7e15b6b | 1fc70f774d38 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T08:15:03Z |
| 20261219T054057Z-599a3815 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | a8e6f7e15b6b | 394221709cd5 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T05:36:39Z |
| 20261219T062144Z-7694c5c3 | transcribe | C | snr20-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | a8e6f7e15b6b | 317eb69c1167 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T06:18:37Z |
| 20261219T045405Z-5418e609 | transcribe | C | snr20-pr | whisper.cpp/ggml-medium-q5_0 | ok | a8e6f7e15b6b | 19fea4b380c3 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T04:51:53Z |
| 20261219T042017Z-2570d856 | transcribe | C | snr20-pr | whisper.cpp/ggml-small-q5_1 | ok | a8e6f7e15b6b | ae85e4a935d7 | a37ee96d9e58 | 41f8c6e04a02 | 2026-12-19T04:19:29Z |
| 20261219T040843Z-bbdadf30 | transcribe | C | snr5-pr | whisper.cpp/ggml-base-q5_1 | ok | 485ec7bc2991 | 422f1ae452ad | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T04:08:29Z |
| 20261219T094314Z-e4674fd2 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3 | ok | 485ec7bc2991 | 64d182b440b9 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T09:36:13Z |
| 20261219T072920Z-a8c2867e | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | 485ec7bc2991 | d75795ecff3f | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T07:23:52Z |
| 20261219T082256Z-45c93584 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-turbo | ok | 485ec7bc2991 | 1fc70f774d38 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T08:19:02Z |
| 20261219T054501Z-db3133d9 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 485ec7bc2991 | 394221709cd5 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T05:40:59Z |
| 20261219T062500Z-19fe3858 | transcribe | C | snr5-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 485ec7bc2991 | 317eb69c1167 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T06:21:47Z |
| 20261219T045620Z-47815b66 | transcribe | C | snr5-pr | whisper.cpp/ggml-medium-q5_0 | ok | 485ec7bc2991 | 19fea4b380c3 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T04:54:07Z |
| 20261219T042336Z-af80a112 | transcribe | C | snr5-pr | whisper.cpp/ggml-small-q5_1 | ok | 485ec7bc2991 | ae85e4a935d7 | 13b7ded577e5 | 41f8c6e04a02 | 2026-12-19T04:20:18Z |
| 20261219T040859Z-6a6e7c04 | transcribe | D | clean-cl | whisper.cpp/ggml-base-q5_1 | ok | 0f1e22a457fd | 422f1ae452ad | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T04:08:44Z |
| 20261219T094937Z-7c60b6ec | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3 | ok | 0f1e22a457fd | 64d182b440b9 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T09:43:25Z |
| 20261219T073447Z-c49c450c | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-q5_0 | ok | 0f1e22a457fd | d75795ecff3f | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T07:29:24Z |
| 20261219T082733Z-0852668d | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-turbo | ok | 0f1e22a457fd | 1fc70f774d38 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T08:23:02Z |
| 20261219T055015Z-55a01293 | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | 0f1e22a457fd | 394221709cd5 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T05:45:04Z |
| 20261219T062825Z-6b252b40 | transcribe | D | clean-cl | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | 0f1e22a457fd | 317eb69c1167 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T06:25:03Z |
| 20261219T045848Z-0018890b | transcribe | D | clean-cl | whisper.cpp/ggml-medium-q5_0 | ok | 0f1e22a457fd | 19fea4b380c3 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T04:56:22Z |
| 20261219T042707Z-976ae6e5 | transcribe | D | clean-cl | whisper.cpp/ggml-small-q5_1 | ok | 0f1e22a457fd | ae85e4a935d7 | e5774b2f6be4 | 41f8c6e04a02 | 2026-12-19T04:23:38Z |
| 20261219T040913Z-a10eb0d5 | transcribe | D | clean-pr | whisper.cpp/ggml-base-q5_1 | ok | afdc31171989 | 422f1ae452ad | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T04:08:59Z |
| 20261219T095752Z-3a7042e5 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3 | ok | afdc31171989 | 64d182b440b9 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T09:49:48Z |
| 20261219T074045Z-2800d7d8 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-q5_0 | ok | afdc31171989 | d75795ecff3f | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T07:34:51Z |
| 20261219T083125Z-e48960ec | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-turbo | ok | afdc31171989 | 1fc70f774d38 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T08:27:39Z |
| 20261219T055437Z-9370ba61 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-turbo-q5_0 | ok | afdc31171989 | 394221709cd5 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T05:50:17Z |
| 20261219T063130Z-81cf0ef6 | transcribe | D | clean-pr | whisper.cpp/ggml-large-v3-turbo-q8_0 | ok | afdc31171989 | 317eb69c1167 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T06:28:28Z |
| 20261219T050116Z-28daf816 | transcribe | D | clean-pr | whisper.cpp/ggml-medium-q5_0 | ok | afdc31171989 | 19fea4b380c3 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T04:58:50Z |
| 20261219T043005Z-f2e518a4 | transcribe | D | clean-pr | whisper.cpp/ggml-small-q5_1 | ok | afdc31171989 | ae85e4a935d7 | 3e80df45e9b1 | 41f8c6e04a02 | 2026-12-19T04:27:09Z |


## Resume and extension commands

```sh
cmake -S . -B build -DTINTO_BUILD_BENCH=ON -DTINTO_WITH_WHISPER=ON -DTINTO_WITH_DIARIZATION=ON
cmake --build build -j
tools/bench/scripts/prepare-tiers.sh "$SCRATCH/tiers" --real-wav REAL.wav --real-ref REAL.txt
tools/bench/scripts/prepare-tier-b.sh ~/tinto-bench-data/mtedx-es/extracted "$SCRATCH/tiers"   # when mTEDx is complete
BENCH_RUN=build/tools/bench/bench-run tools/bench/scripts/run-all.sh "$SCRATCH/tiers" "$SCRATCH/results"
build/tools/bench/bench-report --results-dir "$SCRATCH/results" --catalog tools/bench/candidates.tsv \
  --diarize-catalog tools/bench/candidates/diarization.tsv --silver-reference REAL.txt --run-log "$SCRATCH/results/run-log.txt"
```

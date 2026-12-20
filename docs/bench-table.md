# bench-table.json

The distributable result of the model benchmark (plan `odd/pipeline/staged-jobs`, D9, D11, T20).
`tinto init` reads it to choose one transcription model and one diarization model for the detected
hardware. The C++ parser and lookup are in `core/include/tinto/bench_table.hpp`. The generator and
validator (`bench-table generate|validate`, T20) are documented in
[`tools/bench/README.md`](../tools/bench/README.md); the current table, generated from the final benchmark records, is [`data/bench-table.json`](../data/bench-table.json)
(report: [`docs/benchmarks/`](benchmarks/2026-12-20-staged-jobs-model-benchmark.md)).

## Where it is looked up

First existing file wins: `$TINTO_BENCH_TABLE` (used by tests), `~/.tinto/bench-table.json`
(`$TINTO_HOME` aware), then next to the executable (`bench-table.json` or `../share/tinto/bench-table.json`).
A table that does not parse is reported and ignored; without a valid table the built-in default table
decides, and `tinto init` says so.

## Format (`schema_version` 1)

```json
{
  "schema_version": 1,
  "generated": "2026-12-18T00:00:00Z",
  "tinto_version": "0.2.0",
  "probe": {
    "id": "ggml-base-q5_1", "sha256": "<64 hex>", "file_size_bytes": 59707625,
    "clip_id": "<clip name>", "clip_license": "CC0-1.0", "clip_sha256": "<64 hex>",
    "clip_url": "https://example.org/clip.wav",
    "rtf": [ { "machine_key": "m-0123456789ab", "device": "cpu", "rtf": 0.21 } ]
  },
  "candidates": [
    {
      "id": "large-v3-turbo-q5_0", "kind": "transcription", "eligible": true,
      "variant": "q5_0", "model_version": "large-v3-turbo", "quantization": "q5_0",
      "engine": "whisper.cpp", "engine_version": "1.7.6", "license": "MIT",
      "device": "gpu", "file_size_bytes": 574041195, "sha256": "<64 hex>",
      "wer": 0.081, "peak_ram_mb": 2100, "peak_vram_mb": 2600, "reference_rtf": 0.07
    },
    {
      "id": "some-model", "kind": "transcription", "eligible": false,
      "not_eligible_reason": "no ggml or ONNX export (plan D10)"
    }
  ]
}
```

* `kind` is `transcription` or `diarization`. The quality field is `wer` for transcription and `der`
  for diarization (tier-B/C aggregate, lower is better). Ids are unique in the table; the id is the
  model identifier written to the profile.
* `device` is where `peak_vram_mb` and `reference_rtf` were measured: `cpu` or `gpu`. A `gpu`
  candidate never fits a machine without a GPU.
* An entry with `"eligible": false` is listed but never picked; it only needs `id`, `kind` and
  `not_eligible_reason`.
* The generator also writes extra keys the parser ignores: `provisional` (true only while tier B is
  missing; false in the shipped table), `deciding_tiers`, `deciding_label`, `excluded_models` (models left out on purpose: id, reason, tiers measured, pooled WER there), `selection_variant` (`whole` or `split`: how the audio was fed to the models behind the numbers), `reference_machine`, `machines` (hardware of each
  machine), `records` (count and sha256 of the run IDs behind the table) and `probe.clip_size_bytes`.
  Candidate numbers come from the reference machine; `probe.rtf` has one entry per machine.
* All hashes are 64 lowercase hex characters. Numbers are finite and not negative. Unknown extra
  keys are ignored, so the file can carry data for other tools.
* The parser rejects the whole table when a required field is missing or has the wrong type, with a
  message naming the field (for example `candidates[2]: 'sha256' must be 64 lowercase hex characters`).

## Current table (final)

`data/bench-table.json` is final for this plan under the stated limits (6 tier B excerpts, one run each, greedy decoder, no DER reference, no CUDA or microphone test, no `clip_url`), not release-quality evidence (`provisional` is false, `deciding_label` is `tiers B+C`,
`selection_variant` is `whole`). Candidates were measured on one CPU-only WSL machine (the reference machine,
`m-e5f9762bbc0c`) on tier B (mTEDx) and tier C (noisy controls); the whole recording is decoded in one pass, as the product does.
The pick it gives is `ggml-medium-q5_0` (pooled WER 5.00%, reference RTF 0.529); the pause-split variant, run on tier B only,
gives the same pick (see the [report](benchmarks/2026-12-20-staged-jobs-model-benchmark.md) and its
[split companion](benchmarks/2026-12-20-staged-jobs-model-benchmark-split.md)). `ggml-large-v3` and `ggml-large-v3-q5_0`
were eliminated early (maintainer, 2026-12-19: dominated on tiers A, C and D) and are recorded in `excluded_models`, not as candidates.
"Pooled" WER is the mean of the per-tier means (each deciding tier weighted equally). `peak_ram_mb` is the maximum over all tiers
measured, including the silver tier A (for `ggml-medium-q5_0`: 1270 MB; the maximum over tiers B+C alone is 1208 MB), which is
conservative for the fit gate. Tier A was measured on private audio deleted at T18, so its results cannot be re-run or re-scored.
The exclusion of the two large-v3 models rests on greedy-decoder repetition loops on single clips (no temperature fallback), not on a
measured quality ranking; the picks are conditional on that decoder setup.
Every candidate was measured on the CPU; no GPU entry exists. `probe.rtf` has two machines: the WSL reference and native Windows 11
(same CPU and RTX 3050, CPU build; see the validation below). The calibration clip is a 30 s Spanish clip cut from OpenSLR SLR61
(CC-BY-SA-4.0, attribution to the OpenSLR corpus); its sha256 and licence are recorded.

**Known gaps and honest limits.** `bench-table validate` reports two of them as warnings.

* **No diarization entry.** The only eligible diarization candidate has no DER reference on any tier, so the table has no diarization
  candidate and the built-in diarization default decides (the report's diarization pick rests on fit and speed alone).
* **No `probe.clip_url`.** The calibration clip is not hosted at a stable URL, so `tinto calibrate` needs `--clip` until it is.
* **No CUDA and no microphone testing.** No GPU build was benchmarked, so `gpu` candidates and the cross-device prediction factor are
  unvalidated, and all inputs were files.
* **English-term share is 2.28%.** Tier B (6 mTEDx excerpts, 1027 s, 1491 reference words, taken alphabetically from a pool ranked by
  English share, not hand-picked) is below the 5-15% target of D7. The maintainer accepted it as is on 2026-12-19 (D7 closed; Bangor
  Miami is not downloaded). The benchmark's English lexicon finds no terms in tier B, so the English-term error rate is not measured
  there, and a selection on 6 excerpts with one run each is weak evidence.
* **Split variant.** The pause split used to avoid decoder repetition loops is an approximate energy-based chunking (20 s chunks), not a VAD.
* **Tier A was private.** It was measured on a private recording that was deleted at T18; only the immutable run records remain.

## Selection rule

Per stage, among eligible candidates that fit the machine:

1. **Fit gate:** `peak_ram_mb` at most 80% of the machine's RAM, and for `gpu` candidates `peak_vram_mb`
   at most 80% of its VRAM.
2. **Quality:** keep the candidates within 5% relative of the best error rate (the finalists).
3. **Speed:** the pick is the finalist with the lowest `reference_rtf`; ties go to the smaller file.

There is no RTF threshold. When nothing fits, the stage falls back to the built-in default table.

## Calibration on a new PC (`tinto init`, `tinto calibrate`)

Quality comes from this table; calibration measures speed only (plan D9, D11, T21).

1. Detect the hardware (including VRAM), apply the fit gate and keep the finalists (the lookup above).
   With one finalist the table pick stands and nothing is timed (`decision_source` `bench-table`).
2. Download the probe model (`probe.id`, a ggml file from the whisper.cpp repository) and the
   calibration clip (`probe.clip_url`, optional in the schema; checked against `clip_sha256`;
   `--clip <wav>` replaces it with a local mono 16 kHz WAV).
3. Time the probe on the clip on this machine, once per device present among the finalists.
4. Predict each finalist's RTF as `reference_rtf * probe_rtf_here / probe_rtf_reference`, with a separate
   factor for `cpu` and `gpu` candidates. `probe_rtf_reference` is the geometric mean of the table's
   `probe.rtf` entries of that device. Finalists of a device that cannot be timed are dropped.
5. Pick the fastest predicted finalist (ties to the smaller file) and download only it
   (resumable HTTP range, sha256-checked, published atomically into `~/.tinto/models/`;
   `--lazy` only records the pick).
6. `--verify` times the winner. A measured RTF above `kVerifyRtfTolerance` (2x) times the
   prediction rejects it and the next finalist is downloaded and timed; if every finalist is far
   off, the fastest measured one is kept.

Without network, without a valid table, or on any failure, the built-in default pick is used
and printed (`decision_source` `builtin`). The production timer runs whisper.cpp on the build's
own backend, so it times `gpu` on a machine with an accelerator and `cpu` otherwise; candidates of
the other device are not predicted on that machine until T22 validates a cross-device method.

## RTF prediction validation (T22)

The numbers in this section were measured against the provisional table (tiers D+C) and are kept as the validation record; the final
table's reference RTFs differ (see `data/bench-table.json`), the method and its conclusions do not.

Two machines, same hardware: this PC under WSL (the reference) and native Windows 11, both timed on
the CPU with the same bench-run build settings (12 threads, language `es`). Windows ran the probe
`ggml-base-q5_1` three times on each of the six deciding-tier items (D pr/cl, C 20/10/5/0 dB; the
same audio as the reference) and every other candidate on tier D (pr and cl, one run each). The
probe RTF is 0.0467 on WSL and 0.0430 on Windows. The generator takes both from the run records
(`bench-table generate` with one results directory holding both machines), so the table's reference
probe RTF is their geometric mean, 0.0449.

Prediction as `tinto calibrate` computes it (`reference_rtf * probe_here / probe_reference`) against
the tier D median measured on Windows:

| Candidate | Reference RTF | Predicted | Measured | Error |
|---|---|---|---|---|
| ggml-base-q5_1 (probe) | 0.0469 | 0.056 | 0.043 | -25% |
| ggml-medium-q5_0 | 0.4686 | 0.564 | 0.464 | -18% |
| ggml-large-v3-turbo-q5_0 | 0.9125 | 1.098 | 0.981 | -11% |
| ggml-large-v3-turbo-q8_0 | 0.6229 | 0.750 | 0.684 | -9% |
| ggml-small-q5_1 | 0.4594 | 0.553 | 0.150 | -73% |

(error = measured / predicted - 1; the predictions use the 0.054 probe RTF that `tinto calibrate`
measured on the 30 s clip on Windows.)

* **Method.** For the four non-anomalous candidates the prediction is within 25% and always on the
  slow side (a 30 s clip includes start-up cost that a 300 s item does not). Both machines have the
  same ordering of candidates, so the ordering of the predicted finalists is preserved: the error
  does not change the pick and the `--verify` step stays optional (the 2x tolerance is never close).
  Raw Windows/WSL ratios on tier D are 0.97 (medium), 1.04 (turbo q5_0) and 1.08 (turbo q8_0): the
  quantized larger models are 4-8% slower on Windows while the probe is 8% faster, which is the
  part a single small probe cannot see.
* **Reference data defect.** `ggml-small-q5_1` has reference RTF 0.459 in the table, but the same
  model measures 0.163-0.186 on WSL today and 0.150 on Windows. The reference run was slowed
  (probably contention during the long benchmark). The pick is unaffected because small is not a
  finalist (WER 6.5% against 3.0%), but the value should be measured again on the reference machine.
  Resolved in the final table: after the re-run the reference RTF of `ggml-small-q5_1` is 0.166.
* **Probe bug found and fixed.** The calibration probe used language `auto` while the table's RTFs
  use `es`; the extra language-detection pass inflated the probe RTF by 1.76x and every prediction
  with it. The probe now uses `es`.
* **Not covered.** No GPU build exists on either machine (CUDA toolkit not installed), so the
  cross-device (`gpu`) factor is still unvalidated; the plan's two-machine requirement is met for
  CPU only.

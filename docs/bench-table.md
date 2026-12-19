# bench-table.json

The distributable result of the model benchmark (plan `odd/pipeline/staged-jobs`, D9, D11, T20).
`tinto init` reads it to choose one transcription model and one diarization model for the detected
hardware. The C++ parser and lookup are in `core/include/tinto/bench_table.hpp`. The generator and
validator (`bench-table generate|validate`, T20) are documented in
[`tools/bench/README.md`](../tools/bench/README.md); the current table, generated from the first full
benchmark run, is [`data/bench-table.json`](../data/bench-table.json).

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
* The generator also writes extra keys the parser ignores: `provisional` (true while tier B is
  missing), `deciding_tiers`, `deciding_label`, `reference_machine`, `machines` (hardware of each
  machine), `records` (count and sha256 of the run IDs behind the table) and `probe.clip_size_bytes`.
  Candidate numbers come from the reference machine; `probe.rtf` has one entry per machine.
* All hashes are 64 lowercase hex characters. Numbers are finite and not negative. Unknown extra
  keys are ignored, so the file can carry data for other tools.
* The parser rejects the whole table when a required field is missing or has the wrong type, with a
  message naming the field (for example `candidates[2]: 'sha256' must be 64 lowercase hex characters`).

## Current table (provisional)

`data/bench-table.json` holds the first real numbers: one CPU-only WSL machine, tiers D+C (tier B is
not available yet), so `provisional` is true and the picks are not final. Every candidate was measured
on the CPU; no GPU entry exists until a GPU build is benchmarked (T22 and the native Windows run).
The calibration clip is a 30 s Spanish clip cut from OpenSLR SLR61 (CC-BY-SA-4.0, attribution to the
OpenSLR corpus); its sha256 and licence are recorded, but `probe.clip_url` is empty until the clip is
hosted, so `tinto calibrate` needs `--clip` for now. The table has no eligible diarization candidate
(no DER reference yet), so the built-in diarization default decides. `bench-table validate` reports
these three gaps as warnings.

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

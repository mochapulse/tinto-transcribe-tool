# bench-table.json

The distributable result of the model benchmark (plan `odd/pipeline/staged-jobs`, D9, D11, T20).
`tinto init` reads it to choose one transcription model and one diarization model for the detected
hardware. The C++ parser and lookup are in `core/include/tinto/bench_table.hpp`. The generator that
produces the file from the benchmark runs is a separate task (T20).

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
* All hashes are 64 lowercase hex characters. Numbers are finite and not negative. Unknown extra
  keys are ignored, so the file can carry data for other tools.
* The parser rejects the whole table when a required field is missing or has the wrong type, with a
  message naming the field (for example `candidates[2]: 'sha256' must be 64 lowercase hex characters`).

## Selection rule

Per stage, among eligible candidates that fit the machine:

1. **Fit gate:** `peak_ram_mb` at most 80% of the machine's RAM, and for `gpu` candidates `peak_vram_mb`
   at most 80% of its VRAM.
2. **Quality:** keep the candidates within 5% relative of the best error rate (the finalists).
3. **Speed:** the pick is the finalist with the lowest `reference_rtf`; ties go to the smaller file.

There is no RTF threshold. When nothing fits, the stage falls back to the built-in default table.

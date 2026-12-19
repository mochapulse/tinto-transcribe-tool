# tools/data - public benchmark corpora (plan T19)

Standalone tooling (bash, curl, sha256sum, ffmpeg, jq, and C++ built from this folder). No Python (D10),
not linked to the core, not part of the product build. Data lives **outside the repository** in
`~/tinto-bench-data/` (override with `TINTO_BENCH_DATA`) and is never committed; the scripts refuse to
write inside a git work tree. Corpora are used for local, non-commercial scoring only (plan Q8).

| File | Purpose |
|---|---|
| `licences.tsv` | Licence per corpus, re-checked at the source on 2026-12-18. Only `verified` corpora are downloaded; `unverified` ones (Bangor Miami) are listed in the manifest with no files. |
| `sources.tsv` | Pinned files per corpus (URL, optional md5). |
| `fetch.sh [corpus...]` | Resumable download (`curl -C -`, `.part` then rename on size match), logs to `~/tinto-bench-data/download.log`. `--dry-run` lists what would be fetched. |
| `extract.sh CORPUS...` | Unpacks archives into `<corpus>/extracted/` (MUSAN: noise and music only). |
| `manifest.sh build` | Writes `~/tinto-bench-data/MANIFEST.json`: source URL, revision, licence and status, every file with size and sha256, audio hours, selected IDs, English-term share. |
| `verify.sh sha256\|english-share\|durations\|licences` | Manifest sha256, 5-15% English range, audio duration vs reference timestamps (1 s; `durations FILE 1 --covered` lets audio run longer than its reference, as mTEDx talks do; it still tolerates audio up to the 1 s tolerance shorter than its reference), no data for unverified licences. |
| `mtedx_prepare.sh` | Turns an extracted mTEDx tree into `refs.tsv` (talk, text, last segment end) for selection. |
| `select_lang` (C++) | Deterministic selection: corpus language tags or an English-lexicon heuristic; per-file rules, kept/dropped report, overall English-term share. |
| `noise_mix` (C++) | Overlays MUSAN/DEMAND noise on a clean reference at a fixed SNR (20, 10, 5, 0 dB) with a fixed seed; byte-identical output per seed. |

## Build and test

```sh
cmake -S tools/data -B ~/.cache/drbe-agents/build/t19
cmake --build ~/.cache/drbe-agents/build/t19
ctest --test-dir ~/.cache/drbe-agents/build/t19 --output-on-failure
```

## Typical run

```sh
tools/data/fetch.sh                      # priority order; run under setsid/nohup for the big ones
tools/data/extract.sh musan demand
tools/data/manifest.sh build && tools/data/verify.sh sha256
for snr in 20 10 5 0; do
  noise_mix --clean ref.wav --noise noise.wav --snr $snr --seed 42 --out mixed_snr$snr.wav
done
```

`noise_mix` needs PCM16 WAV at the same sample rate for both inputs; convert with
`ffmpeg -i in.flac -ac 1 -ar 16000 -c:a pcm_s16le out.wav` first.

## Notes

- Bangor Miami: the source site states GPL-3.0-or-later plus usage limits (no development of commercial
  applications), while the Hugging Face mirror says CC-BY-SA-3.0. The conflict keeps it `unverified`.
- AMI and Bangor are distributed as Parquet on Hugging Face; decoding them needs a Parquet reader, which is
  outside this tooling (no Python). The AMI shards are stored untouched.
- `hours` in the manifest is the sum of per-file audio durations (DEMAND counts all 16 channels).
- DEMAND: the record text says CC BY-SA 3.0 and its metadata field says CC BY 4.0; both allow local scoring.
- mTEDx (`es-es/data/{train,valid,test}/{txt,vtt,wav}`, 1016 talks, 212.99 h): `mtedx_prepare.sh` works on the real tree
  unchanged. The audio is the whole talk while the subtitles cover only part of it (994 of 1016 talks are longer than their
  last subtitle, median 10.6 s, up to 311 s), so the duration check uses `--covered` for the full talks and the strict
  1 s check for the excerpts `prepare-tier-b.sh` cuts.
- English-term share on mTEDx: 0.14% over all talks and at most 4.5% for any single talk, so the 5-15% range of D7 cannot
  be reached by selecting talks (ranking by share and keeping 1 h gives 2.8%). `verify.sh english-share` reports the
  failure, which the tooling does not relax; the maintainer accepted the measured 2.28% of the tier B excerpts on 2026-12-19 (D7 closed).

#!/usr/bin/env bash
# Tests for manifest.sh / verify.sh on a tiny synthetic data root.
set -eu
tools="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
export TINTO_BENCH_DATA="$tmp/data" SOURCES_TSV="$tmp/sources.tsv" LICENCES_TSV="$tmp/licences.tsv"
mkdir -p "$TINTO_BENCH_DATA/good" "$TINTO_BENCH_DATA/bad"

printf 'corpus\trelpath\turl\tmd5\ngood\ta.bin\thttps://example.invalid/a.bin\t-\n' > "$SOURCES_TSV"
printf 'corpus\tlicence_source_url\tlicence\tstatus\trevision\tnote\ngood\thttps://example.invalid/l\tCC-BY-4.0\tverified\tr1\tn\nbad\thttps://example.invalid/b\tunknown\tunverified\t-\tn\n' > "$LICENCES_TSV"
printf 'hello benchmark\n' > "$TINTO_BENCH_DATA/good/a.bin"
printf 'secret\n' > "$TINTO_BENCH_DATA/bad/x.bin"

"$tools/manifest.sh" build >/dev/null
m="$TINTO_BENCH_DATA/MANIFEST.json"
want="$(sha256sum "$TINTO_BENCH_DATA/good/a.bin" | cut -d' ' -f1)"
[ "$(jq -r '.corpora[] | select(.corpus=="good") | .files[0].sha256' "$m")" = "$want" ] || fail "manifest sha256 differs from sha256sum"
[ "$(jq -r '.corpora[] | select(.corpus=="good") | .source_urls[0]' "$m")" = "https://example.invalid/a.bin" ] || fail "source url missing"
[ "$(jq -r '.corpora[] | select(.corpus=="good") | .licence' "$m")" = "CC-BY-4.0" ] || fail "licence missing"
[ "$(jq '.corpora[] | select(.corpus=="bad") | .files | length' "$m")" = 0 ] || fail "unverified corpus must list no files"
[ "$(jq -r '.corpora[] | select(.corpus=="bad") | .licence_status' "$m")" = unverified ] || fail "unverified status not recorded"

if "$tools/verify.sh" licences >/dev/null; then fail "licences check should flag data in an unverified corpus"; fi
rm -rf "$TINTO_BENCH_DATA/bad"; "$tools/verify.sh" licences >/dev/null || fail "licences check should pass once removed"
"$tools/verify.sh" sha256 >/dev/null || fail "verify sha256 should pass on pristine data"

printf 'tampered\n' > "$TINTO_BENCH_DATA/good/a.bin"
if "$tools/verify.sh" sha256 >/dev/null; then fail "tampered file must fail sha256 verification"; fi
printf 'hello benchmark\n' > "$TINTO_BENCH_DATA/good/a.bin"
"$tools/verify.sh" sha256 >/dev/null || fail "restored file should verify"
printf 'x' > "$TINTO_BENCH_DATA/good/extra.bin"
if "$tools/verify.sh" sha256 >/dev/null; then fail "unlisted file must fail verification"; fi

# English share gate.
printf '{"english_term_share":0.09,"target_range":[0.05,0.15],"in_target_range":true}\n' > "$tmp/ok.json"
printf '{"english_term_share":0.01,"target_range":[0.05,0.15],"in_target_range":false}\n' > "$tmp/low.json"
"$tools/verify.sh" english-share "$tmp/ok.json" >/dev/null || fail "in-range share should pass"
if "$tools/verify.sh" english-share "$tmp/low.json" >/dev/null; then fail "out-of-range share should fail"; fi

# Duration check against reference timestamps (needs ffmpeg/ffprobe).
if command -v ffmpeg >/dev/null && command -v ffprobe >/dev/null; then
  ffmpeg -loglevel error -f lavfi -i "sine=frequency=440:duration=3" -ar 16000 "$tmp/t.wav"
  printf '%s\t3.6\n' "$tmp/t.wav" > "$tmp/d_ok.tsv"
  printf '%s\t5.0\n' "$tmp/t.wav" > "$tmp/d_bad.tsv"
  "$tools/verify.sh" durations "$tmp/d_ok.tsv" >/dev/null || fail "3.0 s vs 3.6 s should pass the 1 s tolerance"
  if "$tools/verify.sh" durations "$tmp/d_bad.tsv" >/dev/null; then fail "3.0 s vs 5.0 s should fail"; fi
  # --covered: audio longer than its reference (untranscribed tail) passes, a reference that outruns the audio fails.
  printf '%s\t1.0\n' "$tmp/t.wav" > "$tmp/d_tail.tsv"
  if "$tools/verify.sh" durations "$tmp/d_tail.tsv" >/dev/null; then fail "3.0 s audio vs 1.0 s reference should fail without --covered"; fi
  out="$("$tools/verify.sh" durations "$tmp/d_tail.tsv" 1 --covered)" || fail "--covered should accept an untranscribed tail"
  case "$out" in *"1 of 1 audio files run longer"*) ;; *) fail "--covered should count the tail";; esac
  "$tools/verify.sh" durations "$tmp/d_tail.tsv" --covered >/dev/null || fail "--covered as second argument"
  "$tools/verify.sh" durations "$tmp/d_ok.tsv" 1 --covered >/dev/null || fail "--covered still tolerates audio up to 1 s shorter than its reference"
  if "$tools/verify.sh" durations "$tmp/d_bad.tsv" 1 --covered >/dev/null; then fail "reference outrunning the audio should fail with --covered"; fi
fi
echo "test_manifest: all checks passed"

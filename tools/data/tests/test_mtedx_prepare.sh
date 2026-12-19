#!/usr/bin/env bash
# Tests mtedx_prepare.sh on a synthetic mTEDx-shaped tree, then runs select_lang and the duration check.
set -eu
tools="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"; sel="$1"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
s="$tmp/x/es-es/data/train"; mkdir -p "$s/txt" "$s/wav"
printf 'tA_000000_000002 tA 0.0 2.0\ntA_000002_000004 tA 2.0 4.0\ntB_000000_000003 tB 0.0 3.0\n' > "$s/txt/segments"
printf 'hola a todos hoy hablamos de machine learning\ny de software\nsolo una frase corta\n' > "$s/txt/train.es"
if command -v ffmpeg >/dev/null; then
  ffmpeg -loglevel error -f lavfi -i "sine=frequency=300:duration=4.4" -ar 16000 "$s/wav/tA.flac"
  ffmpeg -loglevel error -f lavfi -i "sine=frequency=300:duration=3.2" -ar 16000 "$s/wav/tB.flac"
fi
"$tools/mtedx_prepare.sh" "$tmp/x" "$tmp/o" >/dev/null
[ "$(wc -l < "$tmp/o/refs.tsv")" = 2 ] || fail "expected two talks"
[ "$(awk -F'\t' '$1=="tA"{print $3}' "$tmp/o/refs.tsv")" = "4.000" ] || fail "tA duration should be last segment end"
awk -F'\t' '$1=="tA"{print $2}' "$tmp/o/refs.tsv" | grep -q "machine learning.*software" || fail "tA text not concatenated in order"
"$sel" --in "$tmp/o/refs.tsv" --report "$tmp/r.tsv" --summary "$tmp/s.json" --min-tokens 1 >/dev/null
[ "$(awk -F'\t' '$1=="tA"{print $2}' "$tmp/r.tsv")" = kept ] || fail "tA should be kept"
if command -v ffprobe >/dev/null && [ -f "$s/wav/tA.flac" ]; then
  "$tools/verify.sh" durations "$tmp/o/durations.tsv" >/dev/null || fail "durations within 1 s expected"
fi
echo "test_mtedx_prepare: all checks passed"

#!/usr/bin/env bash
# Tests for extract.sh: MUSAN archives without a top-level LICENSE must extract and be marked done.
set -eu
tools="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
export TINTO_BENCH_DATA="$tmp/data"
mkdir -p "$tmp/src/musan/noise/free-sound" "$tmp/src/musan/music/fma" "$tmp/src/musan/speech/librivox" "$TINTO_BENCH_DATA/musan"
echo n > "$tmp/src/musan/noise/free-sound/n.wav"; echo m > "$tmp/src/musan/music/fma/m.wav"
echo s > "$tmp/src/musan/speech/librivox/s.wav"; echo r > "$tmp/src/musan/README"
tar -czf "$TINTO_BENCH_DATA/musan/musan.tar.gz" -C "$tmp/src" musan
"$tools/extract.sh" musan >/dev/null || fail "extract.sh failed on an archive with no LICENSE"
x="$TINTO_BENCH_DATA/musan/extracted"
[ -f "$x/musan/noise/free-sound/n.wav" ] || fail "noise not extracted"
[ -f "$x/musan/music/fma/m.wav" ] || fail "music not extracted"
[ ! -e "$x/musan/speech" ] || fail "speech must not be extracted"
[ -f "$x/.done-musan.tar.gz" ] || fail "done marker missing"
echo "ok"

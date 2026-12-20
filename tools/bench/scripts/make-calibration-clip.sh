#!/usr/bin/env bash
# Builds the calibration clip used by `tinto calibrate` to time the probe model (plan T20, D11):
# about 30 s of Spanish speech, mono 16 kHz WAV, cut from the first utterances (sorted by name) of
# one OpenSLR archive whose licence is recorded in tools/data/licences.tsv (CC-BY-SA-4.0, verified).
# The clip is audio: it is written outside the repository and never committed. Its sha256 goes to
# bench-table.json via `bench-table generate --clip-file`.
#
# usage: make-calibration-clip.sh ARCHIVE.zip OUT.wav [SECONDS]
# needs: unzip, sox
set -euo pipefail
archive=${1:?usage: make-calibration-clip.sh ARCHIVE.zip OUT.wav [SECONDS]}
out=${2:?usage: make-calibration-clip.sh ARCHIVE.zip OUT.wav [SECONDS]}
seconds=${3:-30}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mapfile -t names < <(unzip -Z1 "$archive" | grep -E '\.wav$' | LC_ALL=C sort | head -n 12)
[ "${#names[@]}" -gt 0 ] || { echo "no .wav files in $archive" >&2; exit 1; }
unzip -q -j "$archive" "${names[@]}" -d "$work"
files=()
for name in "${names[@]}"; do files+=("$work/$(basename "$name")"); done
sox -D "${files[@]}" -r 16000 -c 1 -b 16 "$work/all.wav"
sox -D "$work/all.wav" "$out" trim 0 "$seconds"
echo "wrote $out ($(soxi -D "$out") s, sha256 $(sha256sum "$out" | cut -d' ' -f1))"

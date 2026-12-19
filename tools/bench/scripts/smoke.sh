#!/usr/bin/env bash
# Smoke run of the transcription candidates (plan T14): cuts a short excerpt of a private WAV into
# a scratch directory OUTSIDE the repository, then runs every eligible transcription candidate of
# tools/bench/candidates.tsv through bench-run. Results go to tools/bench/results/ (git-ignored).
#
# usage: smoke.sh <audio.wav> <reference.txt> [candidate-id ...]
#   With no candidate ids, every eligible transcribe candidate whose weights exist runs.
# env:   BENCH_RUN       path to bench-run   (default: build/tools/bench/bench-run)
#        TINTO_WEIGHTS   weights directory   (default: ~/tinto-weights)
#        SMOKE_START     excerpt start, s    (default: 0)
#        SMOKE_SECONDS   excerpt length, s   (default: 60)
#        SMOKE_RESULTS   results directory   (default: tools/bench/results)
#
# The reference excerpt is the proportional slice of the reference words (the reference has no
# timestamps), so the WER of an excerpt is only an approximate smoke signal. Audio, reference and
# excerpts never enter the repository; the scratch directory is removed on exit.
set -euo pipefail

if [ $# -lt 2 ]; then
  sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'
  exit 1
fi
wav=$1; reference=$2; shift 2
here=$(cd "$(dirname "$0")/.." && pwd)
bench_run=${BENCH_RUN:-build/tools/bench/bench-run}
weights=${TINTO_WEIGHTS:-$HOME/tinto-weights}
start=${SMOKE_START:-0}
seconds=${SMOKE_SECONDS:-60}
results=${SMOKE_RESULTS:-$here/results}

command -v ffmpeg >/dev/null || { echo "ffmpeg is required to cut the excerpt" >&2; exit 1; }
[ -x "$bench_run" ] || { echo "bench-run not found: $bench_run (set BENCH_RUN)" >&2; exit 1; }

scratch=$(mktemp -d "${TMPDIR:-/tmp}/tinto-smoke.XXXXXX")
trap 'rm -rf "$scratch"' EXIT

ffmpeg -v error -ss "$start" -t "$seconds" -i "$wav" -ac 1 -ar 16000 -c:a pcm_s16le "$scratch/excerpt.wav"
total=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$wav")
awk -v s="$start" -v n="$seconds" -v d="$total" '
  { for (i = 1; i <= NF; i++) w[++c] = $i }
  END {
    from = int(c * s / d) + 1; to = int(c * (s + n) / d + 0.9999); if (to > c) to = c
    for (i = from; i <= to; i++) printf "%s%s", w[i], (i < to ? " " : "\n")
  }' "$reference" > "$scratch/reference.txt"

status=0
while IFS=$'\t' read -r id task runtime file eligibility reason; do
  [ "$task" = transcribe ] && [ "$eligibility" = eligible ] || continue
  if [ $# -gt 0 ]; then
    match=0; for want in "$@"; do [ "$want" = "$id" ] && match=1; done
    [ $match = 1 ] || continue
  fi
  if [ ! -f "$weights/$file" ]; then echo "skip $id: $weights/$file is missing"; continue; fi
  echo "== $id"
  # Exit 2 means the run was recorded as does-not-fit or error: keep going, report at the end.
  "$bench_run" whisper "$scratch/excerpt.wav" "$scratch/reference.txt" \
      --results-dir "$results" --model-file "$weights/$file" || status=$?
done < <(grep -v '^#' "$here/candidates.tsv" | tail -n +2)
exit $status

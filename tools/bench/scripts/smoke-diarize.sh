#!/bin/sh
# Cuts a 60 s excerpt of a WAV into a scratch directory OUTSIDE the repository and runs the
# sherpa diarization runner on it. The audio may be private: it is never copied into the repo
# and its content is never printed.
#
# usage: smoke-diarize.sh <bench-run> <wav> <segmentation.onnx> <embedding.onnx> [start-sec]
set -eu
if [ "$#" -lt 4 ]; then
  echo "usage: $0 <bench-run> <wav> <segmentation.onnx> <embedding.onnx> [start-sec]" >&2
  exit 1
fi
bench_run=$1 wav=$2 segmentation=$3 embedding=$4 start=${5:-0}
command -v ffmpeg >/dev/null 2>&1 || { echo "ffmpeg is required to cut the excerpt" >&2; exit 1; }
scratch=$(mktemp -d "${TMPDIR:-/tmp}/tinto-bench-smoke.XXXXXX")
trap 'rm -rf "$scratch"' EXIT
ffmpeg -v error -y -ss "$start" -t 60 -i "$wav" -ac 1 -ar 16000 -c:a pcm_s16le "$scratch/excerpt.wav"
"$bench_run" sherpa "$scratch/excerpt.wav" - --segmentation "$segmentation" --embedding "$embedding" \
  --results-dir "$scratch/results" > "$scratch/run-path.txt"
run_file=$(cat "$scratch/run-path.txt")
# Print only measurements and the speaker count, never audio content.
grep -E '"(status|rtf|wall_sec|load_sec|audio_sec|peak_ram_mb|peak_vram_mb|hypothesis_speakers)"' "$run_file"
echo "turns: $(grep -c '"speaker"' "$run_file")"

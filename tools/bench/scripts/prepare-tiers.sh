#!/usr/bin/env bash
# Builds the benchmark inputs for tiers A, D and C into a scratch directory outside the repository
# (plan T16). Output layout, one triple per benchmark item, read by run-all.sh:
#   <tiers>/<id>.wav   16 kHz mono audio     <tiers>/<id>.ref.txt   reference text
#   <tiers>/<id>.tags  KEY=VALUE lines passed to bench-run as --tag (tier, condition, reference_kind, ...)
# Nothing here is ever committed: the audio is private (tier A) or redistributed-restricted (tiers C, D).
#
# Usage: prepare-tiers.sh TIERS_DIR [--real-wav FILE --real-ref FILE]
# Environment: TINTO_BENCH_DATA (default ~/tinto-bench-data), NOISE_MIX (path to the noise_mix binary),
#   SET_SECONDS (target audio per accent set, default 300), STRIDE (take every Nth utterance, default 4),
#   SNRS (default "20 10 5 0"), SEED (default 42), NOISE_ZIP/NOISE_MEMBER (default DEMAND PCAFETER ch01).
set -eu
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
tiers="${1:?usage: prepare-tiers.sh TIERS_DIR [--real-wav FILE --real-ref FILE]}"; shift
real_wav=""; real_ref=""
while [ $# -gt 0 ]; do
  case "$1" in
    --real-wav) real_wav="$2"; shift 2;;
    --real-ref) real_ref="$2"; shift 2;;
    *) echo "unknown argument: $1" >&2; exit 1;;
  esac
done
data="${TINTO_BENCH_DATA:-$HOME/tinto-bench-data}"
set_seconds="${SET_SECONDS:-300}"; stride="${STRIDE:-4}"
snrs="${SNRS:-20 10 5 0}"; seed="${SEED:-42}"
noise_mix="${NOISE_MIX:-$here/../../../build/noise_mix}"
noise_zip="${NOISE_ZIP:-$data/demand/PCAFETER_16k.zip}"; noise_member="${NOISE_MEMBER:-PCAFETER/ch01.wav}"
if git -C "$tiers" rev-parse --is-inside-work-tree >/dev/null 2>&1 && [ -z "${ALLOW_IN_REPO:-}" ]; then
  echo "error: $tiers is inside a git work tree; benchmark inputs must stay outside the repository" >&2; exit 1
fi
mkdir -p "$tiers"
work="$tiers/.work"; mkdir -p "$work"

item() {  # item ID TAGS... : the wav and reference must already exist
  local id="$1"; shift
  : > "$tiers/$id.tags"
  for t in "$@"; do echo "$t" >> "$tiers/$id.tags"; done
}

# --- Tier A: the private real recording, silver reference (D8), plus diarization (speaker count only).
if [ -n "$real_wav" ] && [ -f "$real_wav" ]; then
  ln -sf "$real_wav" "$tiers/tierA-real.wav"
  ln -sf "$real_ref" "$tiers/tierA-real.ref.txt"
  item tierA-real tier=A condition=real reference_kind=silver diarize=yes
  echo "tier A: ready"
else
  echo "tier A: skipped (no --real-wav)"
fi

# --- Tier D: accent controls. Deterministic subset of one OpenSLR set: utterances sorted by id, every
# STRIDE-th taken until SET_SECONDS of audio, concatenated; reference = their line_index texts.
make_accent_set() {  # make_accent_set NAME ZIP
  local name="$1" zip="$2" dir="$work/$1"
  if [ ! -f "$zip" ]; then echo "tier D $name: skipped (missing $zip)"; return 0; fi
  [ -f "$tiers/tierD-clean-$name.wav" ] && { echo "tier D $name: ready (cached)"; return 0; }
  mkdir -p "$dir"
  unzip -oq -j "$zip" -d "$dir"
  local index="$dir/line_index.tsv"
  sort -t$'\t' -k1,1 "$index" | awk -v s="$stride" 'NR % s == 1 || s == 1' > "$dir/candidates.tsv"
  : > "$dir/list.txt"; : > "$dir/ref.txt"
  local total=0 count=0
  while IFS=$'\t' read -r id text; do
    [ -f "$dir/$id.wav" ] || continue
    local d; d="$(ffprobe -v error -show_entries format=duration -of default=nw=1:nk=1 "$dir/$id.wav")"
    echo "file '$dir/$id.wav'" >> "$dir/list.txt"
    printf '%s\n' "$text" >> "$dir/ref.txt"
    total="$(awk -v a="$total" -v b="$d" 'BEGIN{print a+b}')"; count=$((count + 1))
    awk -v t="$total" -v m="$set_seconds" 'BEGIN{exit !(t >= m)}' && break
  done < "$dir/candidates.tsv"
  ffmpeg -v error -y -f concat -safe 0 -i "$dir/list.txt" -ac 1 -ar 16000 -c:a pcm_s16le "$tiers/tierD-clean-$name.wav"
  cp "$dir/ref.txt" "$tiers/tierD-clean-$name.ref.txt"
  item "tierD-clean-$name" tier=D "condition=clean-$name" reference_kind=public
  echo "tier D $name: $count utterances, ${total}s"
  rm -f "$dir"/*.wav
}
make_accent_set pr "$data/openslr-latam-slr74/es_pr_female.zip"
make_accent_set cl "$data/openslr-latam-slr71/es_cl_female.zip"

# --- Tier C: the first accent set mixed with DEMAND noise at fixed SNRs and a fixed seed.
base="$tiers/tierD-clean-pr.wav"
if [ -f "$base" ] && [ -f "$noise_zip" ] && [ -x "$noise_mix" ]; then
  noise="$work/noise.wav"
  if [ ! -f "$noise" ]; then
    unzip -oq -j "$noise_zip" "$noise_member" -d "$work/noise-raw"
    ffmpeg -v error -y -i "$work/noise-raw/$(basename "$noise_member")" -ac 1 -ar 16000 -c:a pcm_s16le "$noise"
  fi
  for snr in $snrs; do
    id="tierC-snr$snr-pr"
    [ -f "$tiers/$id.wav" ] || "$noise_mix" --clean "$base" --noise "$noise" --snr "$snr" --seed "$seed" --out "$tiers/$id.wav"
    cp "$tiers/tierD-clean-pr.ref.txt" "$tiers/$id.ref.txt"
    item "$id" tier=C "condition=snr${snr}-pr" reference_kind=public "noise=DEMAND-PCAFETER" "seed=$seed"
  done
  echo "tier C: ready ($snrs dB)"
else
  echo "tier C: skipped (needs tier D pr set, $noise_zip and the noise_mix binary)"
fi

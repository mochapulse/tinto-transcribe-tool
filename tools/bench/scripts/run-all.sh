#!/usr/bin/env bash
# Full benchmark driver (plan T16). Resumable: a run already recorded (immutable, D12) is never repeated.
#
# For every eligible transcription candidate of candidates.tsv whose weights exist, in ascending file
# size, and every benchmark item in TIERS_DIR (see prepare-tiers.sh / prepare-tier-b.sh), it runs
# bench-run SEQUENTIALLY (RTF is measured, so never run other CPU-heavy work meanwhile). Tier A items
# are repeated REPEATS times (default 3) for a median RTF; other items run once. A model recorded as
# does-not-fit on an item is not retried. Items tagged diarize=yes also get the sherpa diarization
# baseline (speaker count only when the reference is '-').
#
# Usage: run-all.sh TIERS_DIR RESULTS_DIR [--dry-run] [--only-tier T]... [--only-model ID]...
# Environment: BENCH_RUN (bench-run binary, required unless --dry-run), TINTO_WEIGHTS (default
#   ~/tinto-weights), REPEATS (default 3), SEG / EMB (sherpa model files), DIAR_THREADS (default 4),
#   VARIANT (whole, the default, or split: whisper decodes pause-aligned chunks of SPLIT_SEC seconds, default 20),
#   RERUN (a label: whisper runs are tagged rerun=LABEL and counted separately, so a repeat on an idle machine is
#   recorded next to the older runs, which stay on disk; bench-report and bench-table prefer the rerun).
# A chronological log of every attempt (including failures) is appended to RESULTS_DIR/run-log.txt.
# Exit code: 0 all runs recorded or skipped, 1 at least one bench-run failed (not recorded).
set -u
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
catalog="${CATALOG:-$here/../candidates.tsv}"
tiers="${1:?usage: run-all.sh TIERS_DIR RESULTS_DIR [--dry-run] [--only-tier T] [--only-model ID]}"
results="${2:?}"; shift 2
dry=0; only_tiers=(); only_models=()
while [ $# -gt 0 ]; do
  case "$1" in
    --dry-run) dry=1; shift;;
    --only-tier) only_tiers+=("$2"); shift 2;;
    --only-model) only_models+=("$2"); shift 2;;
    *) echo "unknown argument: $1" >&2; exit 1;;
  esac
done
weights="${TINTO_WEIGHTS:-$HOME/tinto-weights}"
repeats="${REPEATS:-3}"; diar_threads="${DIAR_THREADS:-4}"
variant="${VARIANT:-whole}"; split_sec="${SPLIT_SEC:-20}"; rerun="${RERUN:-}"
case "$variant" in whole|split) ;; *) echo "error: VARIANT must be whole or split" >&2; exit 1;; esac
extra=()
[ "$variant" = split ] && extra+=(--split-sec "$split_sec")
[ -n "$rerun" ] && extra+=(--tag "rerun=$rerun")
bench="${BENCH_RUN:-}"
[ "$dry" = 1 ] || [ -x "$bench" ] || { echo "error: set BENCH_RUN to the bench-run binary" >&2; exit 1; }
command -v jq >/dev/null || { echo "error: jq is required" >&2; exit 1; }
mkdir -p "$results"

log() { local line; line="$(date -u +%FT%TZ) $*"; echo "$line"; [ "$dry" = 1 ] || echo "$line" >> "$results/run-log.txt"; }
in_list() { local needle="$1"; shift; [ $# -eq 0 ] && return 0; local x; for x in "$@"; do [ "$x" = "$needle" ] && return 0; done; return 1; }
tag_value() { sed -n "s/^$2=//p" "$1" | head -1; }

# index: one line per recorded run: runner<TAB>model id<TAB>audio name<TAB>status<TAB>variant<TAB>rerun label
refresh_index() {
  index="$(find "$results" -path '*/runs/*.json' -print0 2>/dev/null |
    xargs -0 -r jq -r '[.runner, .inputs.model.id, .inputs.audio_name, .status, (.inputs.settings["tag.variant"] // "whole"), (.inputs.settings["tag.rerun"] // "")] | @tsv' 2>/dev/null || true)"
}
recorded() {  # recorded RUNNER MODEL AUDIO -> prints "<count> <does-not-fit 0|1>" for the current variant and rerun label
  local v=whole rr=""
  if [ "$1" = whisper ]; then v="$variant"; rr="$rerun"; fi  # only whisper runs have variants and reruns
  printf '%s\n' "$index" | awk -F'\t' -v r="$1" -v m="$2" -v a="$3" -v v="$v" -v rr="$rr" \
    '$1==r && (m=="*" || $2==m) && $3==a && $5==v && $6==rr { n++; if ($4=="does-not-fit") d=1 } END { print n+0, d+0 }'
}

# Eligible transcription models with weights present, ascending by file size.
models=()
while IFS=$'\t' read -r id task runtime wpath eligibility _; do
  case "$id" in ''|\#*|id) continue;; esac
  [ "$task" = transcribe ] && [ "$eligibility" = eligible ] || continue
  [ -f "$weights/$wpath" ] || { log "skip $id: weights missing ($weights/$wpath)"; continue; }
  in_list "$id" "${only_models[@]+"${only_models[@]}"}" || continue
  models+=("$(stat -c %s "$weights/$wpath")	$id	$weights/$wpath")
done < "$catalog"
mapfile -t models < <(printf '%s\n' "${models[@]+"${models[@]}"}" | sort -n | grep -v '^$' || true)

items=()
for tags in "$tiers"/*.tags; do
  [ -f "$tags" ] || continue
  id="$(basename "$tags" .tags)"
  tier="$(tag_value "$tags" tier)"
  in_list "$tier" "${only_tiers[@]+"${only_tiers[@]}"}" || continue
  [ -f "$tiers/$id.wav" ] && [ -f "$tiers/$id.ref.txt" ] || { log "skip item $id: wav or reference missing"; continue; }
  items+=("$id")
done

failures=0; executed=0
run_one() {  # run_one RUNNER MODEL_FOR_INDEX ITEM NEEDED -- command args...
  local runner="$1" model="$2" item="$3" needed="$4"; shift 5
  local count dnf
  refresh_index
  read -r count dnf < <(recorded "$runner" "$model" "$item.wav")
  local i="$count"
  while [ "$i" -lt "$needed" ] && [ "$dnf" -eq 0 ]; do
    if [ "$dry" = 1 ]; then
      echo "PLAN $runner $model $item run $((i + 1))/$needed"; executed=$((executed + 1)); i=$((i + 1)); continue
    fi
    log "run $runner $model $item $((i + 1))/$needed"
    "$@"; local rc=$?
    if [ "$rc" -ne 0 ] && [ "$rc" -ne 2 ]; then
      log "FAILED (exit $rc): $runner $model $item"; failures=$((failures + 1)); return 0
    fi
    executed=$((executed + 1)); refresh_index
    read -r count dnf < <(recorded "$runner" "$model" "$item.wav")
    i="$count"
    [ "$rc" -eq 2 ] && [ "$dnf" -eq 1 ] && log "recorded does-not-fit: $model on $item"
    [ "$rc" -eq 2 ] && [ "$dnf" -eq 0 ] && { log "recorded error: $model on $item (not retried)"; return 0; }
  done
  return 0
}

tag_args() { local f="$1" line; while IFS= read -r line; do [ -n "$line" ] && printf '%s\n' "--tag" "$line"; done < "$f"; }

for entry in "${models[@]+"${models[@]}"}"; do
  IFS=$'\t' read -r _size id file <<< "$entry"
  for item in "${items[@]+"${items[@]}"}"; do
    tags="$tiers/$item.tags"; tier="$(tag_value "$tags" tier)"
    needed=1; [ "$tier" = A ] && needed="$repeats"
    mapfile -t targs < <(tag_args "$tags")
    run_one whisper "$id" "$item" "$needed" -- "$bench" whisper "$tiers/$item.wav" "$tiers/$item.ref.txt" \
      --model-file "$file" --model-id "$id" --results-dir "$results" "${targs[@]}" "${extra[@]+"${extra[@]}"}"
  done
done

# Diarization baseline on every item tagged diarize=yes (no turn reference: speaker count and speed only).
for item in "${items[@]+"${items[@]}"}"; do
  tags="$tiers/$item.tags"
  [ "$(tag_value "$tags" diarize)" = yes ] || continue
  if [ "$variant" != whole ] || [ -n "$rerun" ]; then continue; fi  # variants and reruns concern whisper runs only
  seg="${SEG:-$weights/sherpa-onnx-pyannote-segmentation-3-0/model.int8.onnx}"
  emb="${EMB:-$weights/sherpa-onnx-baseline/nemo_en_titanet_small.onnx}"
  [ -f "$seg" ] && [ -f "$emb" ] || { log "skip diarization on $item: sherpa models missing"; continue; }
  mapfile -t targs < <(tag_args "$tags")
  needed=1; [ "$(tag_value "$tags" tier)" = A ] && needed="$repeats"
  run_one sherpa '*' "$item" "$needed" -- "$bench" sherpa "$tiers/$item.wav" - --segmentation "$seg" \
    --embedding "$emb" --threads "$diar_threads" --results-dir "$results" "${targs[@]}"
done

log "done: executed=$executed failures=$failures"
[ "$failures" -eq 0 ]

#!/usr/bin/env bash
# Tier B hook (plan T16/T19): Spanish-dominant talks with occasional English terms, from the
# extracted mTEDx Spanish pack. Safe to run while the data is not there: it reports and exits 0.
# Output uses the same layout as prepare-tiers.sh (<id>.wav, <id>.ref.txt, <id>.tags).
#
# Usage: prepare-tier-b.sh EXTRACTED_DIR TIERS_DIR
# Environment: TALKS (default 4), EXCERPT_SECONDS (default 300), SELECT_LANG (binary), plus the tools/data helpers.
# Selection is the T19 rule (select_lang: Spanish-dominant files ranked by English share, then id); the
# excerpt is the first talk segments that end within EXCERPT_SECONDS, with their subtitle text as reference.
set -eu
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
src="${1:?usage: prepare-tier-b.sh EXTRACTED_DIR TIERS_DIR}"; tiers="${2:?}"
talks="${TALKS:-4}"; excerpt="${EXCERPT_SECONDS:-300}"
select_lang="${SELECT_LANG:-$here/../../../build/select_lang}"
if [ ! -d "$src" ] || [ -z "$(find "$src" -path '*/txt/segments' -print -quit 2>/dev/null)" ]; then
  echo "tier B: skipped (no extracted mTEDx data under $src)"; exit 0
fi
[ -x "$select_lang" ] || { echo "tier B: skipped (select_lang binary not found: $select_lang)"; exit 0; }
mkdir -p "$tiers"; work="$tiers/.work-b"; mkdir -p "$work"
"$here/../../data/mtedx_prepare.sh" "$src" "$work" es >/dev/null
"$select_lang" --in "$work/refs.tsv" --report "$work/report.tsv" --summary "$work/summary.json" \
  --selected "$work/selected.txt" >/dev/null
made=0
while IFS= read -r talk && [ "$made" -lt "$talks" ]; do
  seg="$(find "$src" -path '*/txt/segments' | sort | while read -r s; do grep -q " $talk " "$s" && echo "$s" && break; done)"
  [ -n "$seg" ] || continue
  txt="$(dirname "$seg")"; split="$(basename "$(dirname "$txt")")"; wavdir="$(dirname "$txt")/wav"
  id="tierB-$talk"
  # Segments ending within the excerpt window, and their reference lines (same order).
  paste -d'\t' "$seg" "$txt/$split.es" | awk -F'\t' -v t="$talk" -v max="$excerpt" '
    { split($1, f, " "); if (f[2] == t && f[4] + 0 <= max) { print $2; if (f[4] + 0 > last) last = f[4] + 0 } }
    END { print last > "/dev/stderr" }' > "$tiers/$id.ref.txt" 2> "$work/$talk.last"
  last="$(cat "$work/$talk.last")"
  [ -s "$tiers/$id.ref.txt" ] || { rm -f "$tiers/$id.ref.txt"; continue; }
  ffmpeg -v error -y -i "$wavdir/$talk.flac" -t "$last" -ac 1 -ar 16000 -c:a pcm_s16le "$tiers/$id.wav"
  printf 'tier=B\ncondition=talk-%s\nreference_kind=public\n' "$talk" > "$tiers/$id.tags"
  made=$((made + 1))
done < "$work/selected.txt"
echo "tier B: $made talk excerpts"

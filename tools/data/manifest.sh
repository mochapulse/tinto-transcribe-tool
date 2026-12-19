#!/usr/bin/env bash
# MANIFEST.json builder for ~/tinto-bench-data (plan T19).
#
# Usage: manifest.sh build        write $root/MANIFEST.json from the files on disk
# Records per corpus: source URL(s), revision, licence and its status, every file with
# size and sha256, audio hours (ffprobe), selected file IDs and English-term share when a
# selection report exists in <corpus>/selection/. Corpora whose licence is "unverified"
# are listed with no files and are never downloaded.
set -eu
. "$(dirname "${BASH_SOURCE[0]}")/common.sh"
require_outside_repo
cmd="${1:-build}"
[ "$cmd" = build ] || die "usage: manifest.sh build"

cache="$root/.sha256cache"; touch "$cache"
sha_of() { # path -> sha256, cached by size+mtime
  local p="$1" key
  key="$(stat -c '%s %Y' "$p") $p"
  local hit
  hit="$(grep -F -- "$key " "$cache" | tail -1 | awk '{print $NF}')" || true
  if [ -n "$hit" ]; then echo "$hit"; return; fi
  local s; s="$(sha256sum "$p" | cut -d' ' -f1)"
  printf '%s %s\n' "$key" "$s" >> "$cache"
  echo "$s"
}

hours_of() { # corpus dir -> hours (empty if no audio)
  local d="$1" list key stored
  list="$(find "$d" -type f \( -name '*.wav' -o -name '*.flac' -o -name '*.mp3' -o -name '*.sph' \) ! -name '*.part' | sort)"
  [ -n "$list" ] || return 0
  key="$(printf '%s\n' "$list" | xargs -d '\n' stat -c '%s' | awk '{n++; t+=$1} END{print n":"t}')"
  stored="$d/.hours"
  if [ -f "$stored" ] && [ "$(cut -d' ' -f1 "$stored")" = "$key" ]; then cut -d' ' -f2 "$stored"; return; fi
  local h
  h="$(printf '%s\n' "$list" | xargs -d '\n' -P 8 -n 1 ffprobe -v error -show_entries format=duration -of default=nw=1:nk=1 \
        | awk '{t+=$1} END{printf "%.4f", t/3600}')"
  echo "$key $h" > "$stored"
  echo "$h"
}

out="$root/MANIFEST.json"
tmp="$(mktemp)"
echo '[]' > "$tmp"
while IFS=$'\t' read -r corpus lurl licence status revision note; do
  [ "$corpus" = corpus ] && continue
  urls="$(awk -F'\t' -v c="$corpus" '$1==c{print $3}' "$sources_tsv" | jq -R . | jq -s .)"
  files='[]'
  if [ -d "$root/$corpus" ] && [ "$status" = verified ]; then
    while IFS= read -r p; do
      rel="${p#"$root/$corpus/"}"
      url="$(awk -F'\t' -v c="$corpus" -v r="$rel" '$1==c && $2==r{print $3}' "$sources_tsv")"
      files="$(jq -c --arg path "$rel" --argjson size "$(stat -c %s "$p")" --arg sha "$(sha_of "$p")" --arg url "$url" \
        '. + [{path:$path,size:$size,sha256:$sha,url:$url}]' <<<"$files")"
    done < <(find "$root/$corpus" -type f ! -name '*.part' ! -name '.hours' -not -path "$root/$corpus/extracted/*" \
              -not -path "$root/$corpus/selection/*" -not -path "$root/$corpus/mixed/*" | sort)
  fi
  hours=null
  if [ -d "$root/$corpus" ] && [ "$status" = verified ]; then
    h="$(hours_of "$root/$corpus")"; [ -n "$h" ] && hours="$h"
  fi
  selected=null; share=null; report=null
  if [ -f "$root/$corpus/selection/selected.txt" ]; then
    selected="$(jq -R . < "$root/$corpus/selection/selected.txt" | jq -s .)"
  fi
  if [ -f "$root/$corpus/selection/summary.json" ]; then
    share="$(jq '.english_term_share' "$root/$corpus/selection/summary.json")"
    report='"selection/report.tsv"'
  fi
  jq --arg corpus "$corpus" --arg lurl "$lurl" --arg licence "$licence" --arg status "$status" \
     --arg revision "$revision" --arg note "$note" --argjson urls "$urls" --argjson files "$files" \
     --argjson hours "$hours" --argjson selected "$selected" --argjson share "$share" --argjson report "$report" \
     '. + [{corpus:$corpus, source_urls:$urls, licence_source:$lurl, licence:$licence, licence_status:$status,
            revision:$revision, licence_note:$note, hours:$hours, english_term_share:$share,
            selection_report:$report, selected_ids:$selected, files:$files}]' "$tmp" > "$tmp.n" && mv "$tmp.n" "$tmp"
done < "$licences_tsv"
jq --arg at "$(date -u +%FT%TZ)" '{generated_utc:$at, root:"~/tinto-bench-data", corpora:.}' "$tmp" > "$out"
rm -f "$tmp"
echo "wrote $out ($(jq '[.corpora[].files[]]|length' "$out") files)"

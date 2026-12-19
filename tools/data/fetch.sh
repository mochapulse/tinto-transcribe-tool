#!/usr/bin/env bash
# Resumable downloader for the public benchmark corpora (plan T19).
#
# Usage: fetch.sh [--dry-run] [corpus ...]      (no corpus = all, in priority order)
# Env:   TINTO_BENCH_DATA  data root (default ~/tinto-bench-data), must be outside any git repo
#
# Only corpora whose licence status is "verified" in licences.tsv are downloaded.
# Each file is fetched into <name>.part with `curl -C -` and renamed when its size
# matches the server's Content-Length. Data is never committed.
set -u
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="${TINTO_BENCH_DATA:-$HOME/tinto-bench-data}"
log="$root/download.log"
dry=0
[ "${1:-}" = "--dry-run" ] && { dry=1; shift; }

mkdir -p "$root"
# Refuse to put data inside a git work tree.
if git -C "$root" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  echo "refusing: $root is inside a git work tree" >&2; exit 2
fi

say() { printf '%s %s\n' "$(date -u +%FT%TZ)" "$*" | tee -a "$log"; }

status_of() { awk -F'\t' -v c="$1" '$1==c{print $4}' "$here/licences.tsv"; }

want=("$@")
if [ ${#want[@]} -eq 0 ]; then
  mapfile -t want < <(awk -F'\t' 'NR>1 && !s[$1]++{print $1}' "$here/sources.tsv")
fi

fetch_one() { # corpus relpath url md5
  local c="$1" rel="$2" url="$3" md5="$4"
  local dst="$root/$c/$rel" part
  part="$dst.part"
  mkdir -p "$(dirname "$dst")"
  local want_size
  want_size=$(curl -sIL --retry 3 "$url" | tr -d '\r' | awk 'tolower($1)=="content-length:"{s=$2} END{print s}')
  if [ -f "$dst" ] && { [ -z "$want_size" ] || [ "$(stat -c %s "$dst")" = "$want_size" ]; }; then
    say "skip   $c/$rel (already complete)"; return 0
  fi
  [ "$dry" = 1 ] && { say "would fetch $c/$rel ($want_size bytes)"; return 0; }
  local try
  for try in 1 2 3 4 5; do
    say "fetch  $c/$rel try $try size=${want_size:-?}"
    curl -sSL --fail -C - --retry 5 --retry-delay 5 -o "$part" "$url" 2>>"$log" && break
    sleep 10
  done
  if [ -n "$want_size" ] && [ "$(stat -c %s "$part" 2>/dev/null || echo 0)" != "$want_size" ]; then
    say "FAILED $c/$rel (size mismatch)"; return 1
  fi
  if [ "$md5" != "-" ] && [ "$(md5sum "$part" | cut -d' ' -f1)" != "$md5" ]; then
    say "FAILED $c/$rel (md5 mismatch)"; rm -f "$part"; return 1
  fi
  mv "$part" "$dst"
  say "done   $c/$rel $(stat -c %s "$dst") bytes"
}

rc=0
for c in "${want[@]}"; do
  st="$(status_of "$c")"
  if [ "$st" != "verified" ]; then
    say "SKIP   $c: licence status '${st:-missing}' (only verified corpora are downloaded)"; continue
  fi
  while IFS=$'\t' read -r corpus rel url md5; do
    [ "$corpus" = "$c" ] || continue
    fetch_one "$corpus" "$rel" "$url" "$md5" || rc=1
  done < <(tail -n +2 "$here/sources.tsv")
  say "corpus $c finished"
done
say "all requested corpora processed (rc=$rc)"
exit $rc

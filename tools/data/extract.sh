#!/usr/bin/env bash
# Extracts downloaded archives into <corpus>/extracted/ (idempotent, untrusted data stays under $root).
# Usage: extract.sh CORPUS...
# MUSAN: only noise/ and music/ are extracted (the mixer needs noise, not speech).
set -eu
. "$(dirname "${BASH_SOURCE[0]}")/common.sh"
require_outside_repo
[ $# -gt 0 ] || die "usage: extract.sh CORPUS..."
for c in "$@"; do
  d="$root/$c"; x="$d/extracted"; [ -d "$d" ] || die "no data for $c"
  mkdir -p "$x"
  for a in "$d"/*.zip "$d"/*.tgz "$d"/*.tar.gz; do
    [ -f "$a" ] || continue
    mark="$x/.done-$(basename "$a")"
    [ -f "$mark" ] && { echo "skip $a (extracted)"; continue; }
    echo "extract $a"
    case "$a" in
      *.zip) unzip -q -o "$a" -d "$x/$(basename "$a" .zip)" ;;
      *musan.tar.gz) tar -xzf "$a" -C "$x" --wildcards 'musan/noise/*' 'musan/music/*' 'musan/README' 'musan/LICENSE' ;;
      *) tar -xzf "$a" -C "$x" ;;
    esac
    : > "$mark"
  done
done

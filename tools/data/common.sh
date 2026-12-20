# Shared helpers for the data tools (sourced, not executed).
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="${TINTO_BENCH_DATA:-$HOME/tinto-bench-data}"
sources_tsv="${SOURCES_TSV:-$here/sources.tsv}"
licences_tsv="${LICENCES_TSV:-$here/licences.tsv}"

die() { echo "error: $*" >&2; exit 1; }

require_outside_repo() {
  mkdir -p "$root"
  if git -C "$root" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    die "$root is inside a git work tree; benchmark data must stay outside the repository"
  fi
}

# Audio duration in seconds (empty on failure).
audio_seconds() { ffprobe -v error -show_entries format=duration -of default=nw=1:nk=1 "$1" 2>/dev/null; }

#!/usr/bin/env bash
# Verification checks for the benchmark data (plan T19).
#
#   verify.sh sha256                         every manifest file exists with the recorded size and sha256,
#                                            and no unlisted file sits in a corpus directory
#   verify.sh english-share SUMMARY.json...  each selection summary is inside its target range
#   verify.sh durations FILE.tsv [TOL=1]     lines "audio_path<TAB>reference_end_seconds"; |audio - reference| <= TOL s
#   verify.sh licences                       no file exists for a corpus whose licence is not "verified"
set -eu
. "$(dirname "${BASH_SOURCE[0]}")/common.sh"
cmd="${1:-}"; shift || true
rc=0
case "$cmd" in
  sha256)
    m="$root/MANIFEST.json"; [ -f "$m" ] || die "no $m (run manifest.sh build)"
    n=0
    while IFS=$'\t' read -r corpus path size sha; do
      p="$root/$corpus/$path"; n=$((n+1))
      if [ ! -f "$p" ]; then echo "MISSING $corpus/$path"; rc=1; continue; fi
      [ "$(stat -c %s "$p")" = "$size" ] || { echo "SIZE MISMATCH $corpus/$path"; rc=1; continue; }
      [ "$(sha256sum "$p" | cut -d' ' -f1)" = "$sha" ] || { echo "SHA256 MISMATCH $corpus/$path"; rc=1; }
    done < <(jq -r '.corpora[] | .corpus as $c | .files[] | [$c, .path, .size, .sha256] | @tsv' "$m")
    while IFS= read -r c; do
      [ -d "$root/$c" ] || continue
      while IFS= read -r p; do
        rel="${p#"$root/$c/"}"
        jq -e --arg c "$c" --arg r "$rel" '.corpora[] | select(.corpus==$c) | .files[] | select(.path==$r)' "$m" >/dev/null \
          || { echo "UNLISTED $c/$rel"; rc=1; }
      done < <(find "$root/$c" -type f ! -name '*.part' ! -name '.hours' -not -path "$root/$c/extracted/*" \
                -not -path "$root/$c/selection/*" -not -path "$root/$c/mixed/*")
    done < <(jq -r '.corpora[].corpus' "$m")
    echo "sha256: checked $n files, rc=$rc"
    ;;
  english-share)
    [ $# -gt 0 ] || die "usage: verify.sh english-share SUMMARY.json..."
    for s in "$@"; do
      if jq -e '.in_target_range == true' "$s" >/dev/null; then
        echo "ok   $s share=$(jq .english_term_share "$s")"
      else
        echo "FAIL $s share=$(jq .english_term_share "$s") outside $(jq -c .target_range "$s")"; rc=1
      fi
    done
    ;;
  durations)
    f="${1:?usage: verify.sh durations FILE.tsv [TOL]}"; tol="${2:-1}"; n=0
    while IFS=$'\t' read -r audio ref; do
      [ -n "$audio" ] || continue
      n=$((n+1)); d="$(audio_seconds "$audio")"
      if [ -z "$d" ]; then echo "UNREADABLE $audio"; rc=1; continue; fi
      if ! awk -v d="$d" -v r="$ref" -v t="$tol" 'BEGIN{x=d-r; if(x<0)x=-x; exit !(x<=t)}'; then
        echo "DURATION MISMATCH $audio audio=$d reference=$ref"; rc=1
      fi
    done < "$f"
    echo "durations: checked $n files, rc=$rc"
    ;;
  licences)
    while IFS=$'\t' read -r corpus _ _ status _; do
      [ "$corpus" = corpus ] && continue
      if [ "$status" != verified ] && [ -n "$(ls -A "$root/$corpus" 2>/dev/null)" ]; then
        echo "UNVERIFIED corpus has data: $corpus"; rc=1
      fi
    done < "$licences_tsv"
    echo "licences: rc=$rc"
    ;;
  *) die "usage: verify.sh sha256|english-share|durations|licences" ;;
esac
exit $rc

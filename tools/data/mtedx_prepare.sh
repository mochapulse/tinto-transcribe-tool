#!/usr/bin/env bash
# Builds select_lang input from an extracted mTEDx language pack (plan T19).
# Usage: mtedx_prepare.sh EXTRACTED_DIR OUT_DIR [LANG=es]
# Expects <split>/txt/segments ("<utt> <talk> <start> <end>") and <split>/txt/<split>.<LANG>
# (one reference line per segment, same order) plus <split>/wav/<talk>.flac, under any prefix.
# Writes OUT_DIR/refs.tsv     (talk id, reference text, last segment end in seconds)
#        OUT_DIR/durations.tsv (audio path, last segment end) for `verify.sh durations`.
set -eu
src="${1:?usage: mtedx_prepare.sh EXTRACTED_DIR OUT_DIR [LANG]}"; out="${2:?}"; lang="${3:-es}"
mkdir -p "$out"; : > "$out/refs.tsv"; : > "$out/durations.tsv"
while IFS= read -r seg; do
  txt="$(dirname "$seg")"; splitdir="$(dirname "$txt")"; split="$(basename "$splitdir")"
  ref="$txt/$split.$lang"; [ -f "$ref" ] || { echo "skip $seg: no $ref" >&2; continue; }
  paste -d'\t' "$seg" "$ref" | awk -F'\t' -v wav="$splitdir/wav" -v refs="$out/refs.tsv" -v durs="$out/durations.tsv" '
    { split($1, f, " "); talk = f[2]; end = f[4] + 0
      text[talk] = text[talk] " " $2
      if (end > last[talk]) last[talk] = end }
    END { for (t in text) { gsub(/[\t\r\n]+/, " ", text[t])
            printf "%s\t%s\t%.3f\n", t, text[t], last[t] >> refs
            printf "%s/%s.flac\t%.3f\n", wav, t, last[t] >> durs } }'
done < <(find "$src" -path '*/txt/segments' | sort)
sort -o "$out/refs.tsv" "$out/refs.tsv"; sort -o "$out/durations.tsv" "$out/durations.tsv"
echo "talks: $(wc -l < "$out/refs.tsv")"

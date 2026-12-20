#!/usr/bin/env bash
# Tests for select_lang: rules, English-term share, budget, determinism, range gate.
set -eu
bin="$1"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

A="hoy vamos a hablar sobre la inteligencia artificial en nuestras escuelas"
B="el machine learning y los datos del cloud son parte del software"
rep() { local s="$1" n="$2" o=""; for _ in $(seq "$n"); do o="$o $s."; done; printf '%s' "$o"; }

{
  printf 'talk_mixed\t%s\t600\n' "$(rep "$A" 6)$(rep "$B" 2)"
  printf 'talk_mixed2\t%s\t900\n' "$(rep "$A" 5)$(rep "$B" 1)"
  printf 'talk_english\t%s\t300\n' "$(rep "the team is working on the new software and we want to share the data" 8)"
  printf 'talk_short\thola mundo\t5\n'
  printf 'talk_tagged\t%s\t400\t0.90\n' "$(rep "$A" 8)"
} > "$tmp/refs.tsv"

"$bin" --in "$tmp/refs.tsv" --report "$tmp/r1.tsv" --summary "$tmp/s1.json" --selected "$tmp/sel1.txt" >/dev/null
verdict() { awk -F'\t' -v id="$2" '$1==id{print $2}' "$1"; }
[ "$(verdict "$tmp/r1.tsv" talk_mixed)" = kept ] || fail "talk_mixed should be kept"
[ "$(verdict "$tmp/r1.tsv" talk_english)" = "dropped:english_dominant" ] || fail "english talk not dropped"
[ "$(verdict "$tmp/r1.tsv" talk_short)" = "dropped:too_short" ] || fail "short talk not dropped"
[ "$(verdict "$tmp/r1.tsv" talk_tagged)" = kept ] || fail "tagged talk should be kept"
src="$(awk -F'\t' '$1=="talk_tagged"{print $6}' "$tmp/r1.tsv")"
[ "$src" = tag ] || fail "tagged talk must use the corpus tag, got $src"
# The tag (0.90 Spanish) gives a 10% English share for that file.
sh="$(awk -F'\t' '$1=="talk_tagged"{printf "%.2f", $5}' "$tmp/r1.tsv")"
[ "$sh" = "0.10" ] || fail "tag share expected 0.10, got $sh"
sed -n 's/.*"files_kept": \([0-9]*\).*/\1/p' "$tmp/s1.json" | grep -qx 3 || fail "files_kept should be 3"
grep -q '"in_target_range": true' "$tmp/s1.json" || fail "overall share should be in range: $(grep share "$tmp/s1.json")"

# Determinism: identical report, summary and selection on a second run.
"$bin" --in "$tmp/refs.tsv" --report "$tmp/r2.tsv" --summary "$tmp/s2.json" --selected "$tmp/sel2.txt" >/dev/null
cmp -s "$tmp/r1.tsv" "$tmp/r2.tsv" || fail "report not deterministic"
cmp -s "$tmp/sel1.txt" "$tmp/sel2.txt" || fail "selection not deterministic"
sed 's/"input": ".*"/"input": ""/' "$tmp/s1.json" > "$tmp/s1n"; sed 's/"input": ".*"/"input": ""/' "$tmp/s2.json" > "$tmp/s2n"
cmp -s "$tmp/s1n" "$tmp/s2n" || fail "summary not deterministic"

# Budget: 0.2 h (720 s) keeps only the highest-English eligible files that fit.
"$bin" --in "$tmp/refs.tsv" --report "$tmp/r3.tsv" --summary "$tmp/s3.json" --hours-budget 0.2 >/dev/null
[ "$(verdict "$tmp/r3.tsv" talk_mixed2)" = "dropped:over_budget" ] || fail "budget rule not applied"
[ "$(verdict "$tmp/r3.tsv" talk_tagged)" = kept ] || fail "highest-English file (tag 0.10) should survive the budget"
[ "$(verdict "$tmp/r3.tsv" talk_mixed)" = "dropped:over_budget" ] || fail "second file exceeds the 720 s budget"

# Range gate: all-Spanish input has ~0% English, so --require-range must exit 3.
printf 'only_es\t%s\t100\n' "$(rep "$A" 10)" > "$tmp/es.tsv"
set +e; "$bin" --in "$tmp/es.tsv" --report "$tmp/r4.tsv" --summary "$tmp/s4.json" --require-range >/dev/null; rc=$?; set -e
[ "$rc" = 3 ] || fail "--require-range should exit 3, got $rc"
echo "test_select: all checks passed"

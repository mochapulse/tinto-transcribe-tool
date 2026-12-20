#!/usr/bin/env bash
# bench-report command line: the rerun rule and the variant filter must be applied by the binary itself.
# Usage: test_report_cli.sh BENCH_REPORT
set -eu
exe="$1"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
m="$tmp/res/m-test"; mkdir -p "$m/runs"
printf '{"machine_key":"m-test","hardware":{"cpu":"cpu","threads":4,"ram_gb":8,"gpu":"","accel":"cpu","vram_mb":0}}' > "$m/machine.json"
rec() {  # rec RUN_ID TIER COND WER RTF EXTRA_SETTINGS_JSON
  printf '{"run_id":"%s","task":"transcribe","status":"ok","inputs":{"audio_name":"a.wav","model":{"id":"m/small","size_bytes":1048576},"settings":{"tag.tier":"%s","tag.condition":"%s","tag.reference_kind":"public","accel_used":"cpu"%s}},"metrics":{"rtf":%s,"load_sec":1,"audio_sec":100,"peak_ram_mb":500,"peak_vram_mb":null,"wer":%s}}\n' \
    "$1" "$2" "$3" "$6" "$5" "$4" > "$m/runs/$1.json"
}
rec old-run D clean 0.10 0.401 ""
rec rerun-run D clean 0.10 0.202 ',"tag.rerun":"idle"'
rec split-run D clean 0.30 0.303 ',"tag.variant":"split"'
whole="$("$exe" --results-dir "$tmp/res")"
echo "$whole" | grep -q "0.202" || fail "the rerun must appear in the whole-variant table"
echo "$whole" | grep -E '^\| m/small \| clean \|' | grep -q "0.401" && fail "the superseded run must not appear in the table"
echo "$whole" | grep -q "superseded by a later run tagged .rerun.*old-run" || fail "the superseded run id must be listed"
echo "$whole" | grep -E '^\| m/small \| clean \|' | grep -q "0.303" && fail "the split run must not reach the whole-variant table"
split="$("$exe" --results-dir "$tmp/res" --variant split)"
echo "$split" | grep -E '^\| m/small \| clean \|' | grep -q "0.303" || fail "the split table must hold the split run"
echo "$split" | grep -E '^\| m/small \| clean \|' | grep -q "0.202" && fail "the whole-variant rerun must not reach the split table"
excl="$("$exe" --results-dir "$tmp/res" --exclude-model "m/small=dominated in test")"
echo "$excl" | grep -q "### Excluded models" || fail "the exclusions section must be printed"
echo "$excl" | grep -q "| m/small | dominated in test | D | 10.00% | 1 |" || fail "reason, tiers, pooled WER and runs must be listed"
echo "$excl" | grep -q "| m/small (excluded) |" || fail "excluded rows stay in the tier tables, marked"
if "$exe" --results-dir "$tmp/res" --exclude-model nore >/dev/null 2>&1; then fail "an exclusion without a reason must be refused"; fi
echo "test_report_cli: all checks passed"

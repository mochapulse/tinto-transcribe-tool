#!/usr/bin/env bash
# Tests for run-all.sh (resume, repeats, does-not-fit, tier filter, dry run, diarization) and the tier B
# hook, using a fake bench-run so no model is needed. Usage: test_run_all.sh SCRIPTS_DIR [SELECT_LANG]
set -eu
scripts="$1"; select_lang="${2:-}"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

mkdir -p "$tmp/w/whisper.cpp" "$tmp/tiers" "$tmp/res"
head -c 1000 /dev/zero > "$tmp/w/whisper.cpp/small.bin"
head -c 3000 /dev/zero > "$tmp/w/whisper.cpp/big.bin"
head -c 10 /dev/zero > "$tmp/w/seg.onnx"; head -c 10 /dev/zero > "$tmp/w/emb.onnx"
printf 'id\ttask\truntime\tweights\teligibility\treason\n' > "$tmp/cat.tsv"
printf 'm/small\ttranscribe\twhisper.cpp\twhisper.cpp/small.bin\teligible\t\n' >> "$tmp/cat.tsv"
printf 'm/big\ttranscribe\twhisper.cpp\twhisper.cpp/big.bin\teligible\t\n' >> "$tmp/cat.tsv"
printf 'm/nemo\ttranscribe\tnemo\tnemo/x.nemo\tnot-eligible\tno onnx\n' >> "$tmp/cat.tsv"
printf 'm/absent\ttranscribe\twhisper.cpp\twhisper.cpp/absent.bin\teligible\t\n' >> "$tmp/cat.tsv"

item() {  # item ID TIER [extra tag]
  : > "$tmp/tiers/$1.wav"; echo "texto" > "$tmp/tiers/$1.ref.txt"
  printf 'tier=%s\ncondition=%s\nreference_kind=public\n%s\n' "$2" "$1" "${3:-}" > "$tmp/tiers/$1.tags"
}
item tierA-real A diarize=yes
item tierD-x D
item tierB-talk B

# Fake bench-run: writes one record per call, like the real one; FAKE_DNF names a model that never fits.
cat > "$tmp/fake-bench" <<'FAKE'
#!/usr/bin/env bash
runner="$1"; wav="$2"; shift 3
model="sherpa-fake"; results=""; settings=""
while [ $# -gt 0 ]; do
  case "$1" in
    --model-id) model="$2"; shift 2;;
    --results-dir) results="$2"; shift 2;;
    --split-sec) settings="$settings\"tag.variant\":\"split\",\"chunking\":\"$2\","; shift 2;;
    --tag) case "$2" in rerun=*) settings="$settings\"tag.rerun\":\"${2#rerun=}\","; esac; shift 2;;
    *) shift;;
  esac
done
status=ok; [ "${FAKE_DNF:-}" = "$model" ] && status=does-not-fit
mkdir -p "$results/m-fake/runs"
printf '{"runner":"%s","status":"%s","inputs":{"model":{"id":"%s"},"audio_name":"%s","settings":{%s"x":"y"}}}\n' \
  "$runner" "$status" "$model" "$(basename "$wav")" "$settings" > "$results/m-fake/runs/$(date +%s%N)-$RANDOM.json"
[ "$status" = ok ] || exit 2
FAKE
chmod +x "$tmp/fake-bench"
count() { find "$tmp/res" -name '*.json' | wc -l | tr -d ' '; }
export BENCH_RUN="$tmp/fake-bench" TINTO_WEIGHTS="$tmp/w" CATALOG="$tmp/cat.tsv" SEG="$tmp/w/seg.onnx" EMB="$tmp/w/emb.onnx"

# Dry run executes nothing and plans: 2 models x (3 + 1 + 1) + 3 diarization runs = 13.
planned="$("$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --dry-run | grep -c '^PLAN')"
[ "$planned" = 13 ] || fail "dry run should plan 13 runs, got $planned"
[ "$(count)" = 0 ] || fail "dry run must not record anything"

# Tier filter.
"$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --only-tier B >/dev/null
[ "$(count)" = 2 ] || fail "--only-tier B should record 2 runs, got $(count)"

# Full run: only the missing 11 are executed; A repeated 3 times.
"$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" | grep -q 'executed=11 failures=0' || fail "full run should execute 11"
[ "$(count)" = 13 ] || fail "expected 13 records, got $(count)"
a="$(grep -l '"tierA-real.wav"' "$tmp"/res/m-fake/runs/*.json | xargs grep -l '"m/small"' | wc -l | tr -d ' ')"
[ "$a" = 3 ] || fail "tier A should have 3 repeats for m/small, got $a"
[ "$(grep -l '"runner":"sherpa"' "$tmp"/res/m-fake/runs/*.json | wc -l | tr -d ' ')" = 3 ] || fail "3 sherpa runs expected"

# Resume: nothing left to do, nothing added.
"$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" | grep -q 'executed=0 failures=0' || fail "resume must execute 0"
[ "$(count)" = 13 ] || fail "resume changed the record count"

# VARIANT=split: whisper only (no diarization), counted apart from the whole-recording runs, resumable.
[ "$(VARIANT=split "$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --dry-run | grep -c '^PLAN')" = 10 ] \
  || fail "split dry run should plan 2 models x (3+1+1) whisper runs only"
VARIANT=split "$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --only-tier B | grep -q 'executed=2 failures=0' || fail "split B should execute 2"
VARIANT=split "$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --only-tier B | grep -q 'executed=0' || fail "split resume must execute 0"
[ "$(grep -l '"tag.variant":"split"' "$tmp"/res/m-fake/runs/*.json | wc -l | tr -d ' ')" = 2 ] || fail "2 split records expected"
grep -h '"tag.variant":"split"' "$tmp"/res/m-fake/runs/*.json | grep -q '"chunking":"20"' || fail "default SPLIT_SEC is 20"
"$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" | grep -q 'executed=0 failures=0' || fail "split runs must not satisfy the whole variant"
if VARIANT=other "$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --dry-run >/dev/null 2>&1; then fail "unknown VARIANT must fail"; fi

# RERUN=label: new whisper runs next to the old ones, tagged, counted separately, resumable; no diarization.
RERUN=idle "$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --only-tier B | grep -q 'executed=2 failures=0' || fail "rerun B should execute 2"
RERUN=idle "$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --only-tier B | grep -q 'executed=0' || fail "rerun resume must execute 0"
[ "$(grep -l '"tag.rerun":"idle"' "$tmp"/res/m-fake/runs/*.json | wc -l | tr -d ' ')" = 2 ] || fail "2 rerun records expected"
[ "$(RERUN=idle "$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --dry-run | grep -c '^PLAN.*sherpa')" = 0 ] || fail "rerun must not plan diarization"

# A model recorded as does-not-fit is tried once per item, not repeated.
rm -rf "$tmp/res"; mkdir "$tmp/res"
FAKE_DNF=m/big "$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --only-model m/big >/dev/null
big="$(grep -l '"m/big"' "$tmp"/res/m-fake/runs/*.json | wc -l | tr -d ' ')"
[ "$big" = 3 ] || fail "m/big does-not-fit should leave 1 record per item (3), got $big"
FAKE_DNF=m/big "$scripts/run-all.sh" "$tmp/tiers" "$tmp/res" --only-model m/big | grep -q 'executed=0' || fail "does-not-fit must not retry"

# Tier B hook: no data is not an error.
out="$("$scripts/prepare-tier-b.sh" "$tmp/nodata" "$tmp/tb")"
echo "$out" | grep -q 'skipped' || fail "tier B without data should be skipped: $out"
[ ! -e "$tmp/tb/tierB-talk1.wav" ] || fail "no tier B items without data"

# Tier B hook with a synthetic mTEDx tree: Spanish-dominant talk with a few English terms.
if [ -n "$select_lang" ] && [ -x "$select_lang" ] && command -v ffmpeg >/dev/null; then
  seg="$tmp/mtedx/es-es/data/train/txt"; mkdir -p "$seg" "$tmp/mtedx/es-es/data/train/wav"
  ffmpeg -v error -y -f lavfi -i "sine=frequency=300:duration=40" -ar 16000 -ac 1 "$tmp/mtedx/es-es/data/train/wav/talk1.flac"
  : > "$seg/segments"; : > "$seg/train.es"
  s=0
  for n in 1 2 3 4; do
    printf 'talk1_%d talk1 %d.0 %d.0\n' "$n" "$s" "$((s + 10))" >> "$seg/segments"
    echo "hoy vamos a hablar sobre la inteligencia artificial en nuestras escuelas y el machine learning de los datos que usamos en casa todos los dias para aprender mejor" >> "$seg/train.es"
    s=$((s + 10))
  done
  out="$(TALKS=2 EXCERPT_SECONDS=25 SELECT_ARGS="--hours-budget 1" SELECT_LANG="$select_lang" "$scripts/prepare-tier-b.sh" "$tmp/mtedx" "$tmp/tb")"
  echo "$out" | grep -q 'tier B: 1 talk' || fail "tier B hook should produce one excerpt: $out"
  echo "$out" | grep -q 'English-term share of the excerpts' || fail "tier B should report the excerpt English share: $out"
  share="$(jq -r .english_term_share "$tmp/tb/.work-b/excerpt-summary.json")"
  awk -v s="$share" 'BEGIN{exit !(s > 0.03 && s < 0.15)}' || fail "excerpt English share should be about 1 term in 30, got $share"
  [ -f "$tmp/tb/tierB-talk1.wav" ] || fail "tierB-talk1.wav missing"
  [ "$(wc -l < "$tmp/tb/tierB-talk1.ref.txt" | tr -d ' ')" = 2 ] || fail "excerpt should hold the 2 segments ending within 25 s"
  grep -qx 'tier=B' "$tmp/tb/tierB-talk1.tags" || fail "tier B tag missing"
  # A failure of the second select_lang call (the excerpt English share) must fail the hook, not be masked.
  cat > "$tmp/flaky-select" <<FLAKY
#!/usr/bin/env bash
n=\$(cat "$tmp/select.count" 2>/dev/null || echo 0); echo \$((n + 1)) > "$tmp/select.count"
[ "\$n" -ge 1 ] && exit 9
exec "$select_lang" "\$@"
FLAKY
  chmod +x "$tmp/flaky-select"; rm -rf "$tmp/tb2"
  if TALKS=2 EXCERPT_SECONDS=25 SELECT_LANG="$tmp/flaky-select" "$scripts/prepare-tier-b.sh" "$tmp/mtedx" "$tmp/tb2" >/dev/null 2>&1; then
    fail "a failing excerpt-share select_lang must make prepare-tier-b.sh exit nonzero"
  fi
  d="$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$tmp/tb/tierB-talk1.wav")"
  awk -v d="$d" 'BEGIN{exit !(d > 19.5 && d < 20.5)}' || fail "excerpt duration should be 20 s, got $d"
else
  echo "SKIP: tier B hook with data (needs select_lang and ffmpeg)" >&2
fi
echo "run-all tests passed"

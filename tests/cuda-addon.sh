#!/usr/bin/env bash
set -euo pipefail
binary=$(realpath "$1")
helper=$(realpath "$2")
driver_dir=$(dirname "$(realpath "$3")")
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT

check_exit() {
  local expected=$1 result=0
  shift
  "$@" || result=$?
  test "$result" = "$expected"
}

for pair in compatible:0 old:4 no-device:3 unsupported:5; do
  TINTO_TEST_CUDA_DRIVER=${pair%:*} LD_LIBRARY_PATH="$driver_dir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    check_exit "${pair#*:}" "$helper" --hardware
done

# The command line around the add-on. Downloads are pinned by size and sha256, so a fixture
# cannot complete one here: the installation itself is covered by tests/cuda-install.cpp.
mkdir -p "$root/install" "$root/bin"
cp "$binary" "$root/install/tinto"
export LD_LIBRARY_PATH="$(dirname "$binary")/../bin:$driver_dir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export PATH="$root/bin:$PATH"
export TINTO_HOME="$root/data with spaces"
export CUDA_FIXTURE_TRANSFER_LOG="$root/transfers"
tinto="$root/install/tinto"
addon="$TINTO_HOME/cuda/0.3.3/linux-x86_64"
active="$addon/active"

cat > "$root/install/tinto-cuda-probe" <<'HELPER'
#!/bin/sh
case ${1:-} in
  --hardware) exit "${CUDA_FIXTURE_HARDWARE:-0}" ;;
  --module-dir)
    test "${CUDA_FIXTURE_REJECT:-0}" = 0 && test -s "$2/libggml-cuda.so" ;;
  *) exit 1 ;;
esac
HELPER

# Never touches the network: logs the URL and writes a few bytes.
cat > "$root/bin/curl" <<'CURL'
#!/usr/bin/env bash
set -eu
if [[ $1 == --version ]]; then exit 0; fi
while [[ $1 != --output ]]; do shift; done
output=$2
url=$3
printf '%s\n' "$url" >> "$CUDA_FIXTURE_TRANSFER_LOG"
if [[ ${CUDA_FIXTURE_INTERRUPTED:-0} == 1 ]]; then
  printf 'li' > "$output"
  exit 1
fi
printf 'wrong content' > "$output"
CURL
chmod +x "$root/bin/curl" "$root/install/tinto-cuda-probe"

CUDA_FIXTURE_HARDWARE=3 check_exit 1 "$tinto" init --cuda
test ! -e "$CUDA_FIXTURE_TRANSFER_LOG"
"$tinto" init -n --json | grep -q '"decision_source"'
test ! -e "$CUDA_FIXTURE_TRANSFER_LOG"
printf 'profile sentinel\n' > "$TINTO_HOME/profile.json"
mkdir -p "$TINTO_HOME/jobs/example" "$TINTO_HOME/models"
printf 'job sentinel\n' > "$TINTO_HOME/jobs/example/keep"
printf 'model sentinel\n' > "$TINTO_HOME/models/keep"
check_unchanged() {
  test "$(cat "$TINTO_HOME/profile.json")" = 'profile sentinel'
  test "$(cat "$TINTO_HOME/jobs/example/keep")" = 'job sentinel'
  test "$(cat "$TINTO_HOME/models/keep")" = 'model sentinel'
}

# 340628696 + 1549648 + 798288312 pinned bytes.
"$tinto" init --cuda --json > "$root/result" 2>&1 && exit 1
printf '{"jsonrpc":"2.0","id":1,"method":"cuda_setup","params":{}}\n' |
  "$tinto" serve | grep -q '"download_bytes":1140466656'

CUDA_FIXTURE_INTERRUPTED=1 check_exit 1 "$tinto" init --cuda
test ! -e "$active"
test "$(cat "$addon/download/libggml-cuda.so.part")" = li
grep -qx 'https://github.com/mochapulse/tinto-transcribe-tool/releases/download/cuda-v0.3.3/tinto-cuda-linux-x86_64-libggml-cuda.so' \
  "$CUDA_FIXTURE_TRANSFER_LOG"
check_exit 1 "$tinto" init --cuda
test ! -e "$active"
test ! -e "$addon/download/libggml-cuda.so"
check_unchanged

# An add-on installed by tinto 0.3.3 is used as it is: no transfer.
mkdir -p "$active"
printf 'installed by 0.3.3\n' > "$active/libggml-cuda.so"
cp "$CUDA_FIXTURE_TRANSFER_LOG" "$root/previous-transfers"
"$tinto" init --cuda --json > "$root/result"
grep -q '"available":true' "$root/result"
grep -q '"installed":true' "$root/result"
CUDA_FIXTURE_REJECT=1 check_exit 1 "$tinto" init --cuda
cmp "$CUDA_FIXTURE_TRANSFER_LOG" "$root/previous-transfers"
test "$(cat "$active/libggml-cuda.so")" = 'installed by 0.3.3'
check_unchanged

if command -v script >/dev/null; then
  rm -r "$active"
  printf '0\n' | script -qec "$tinto init" /dev/null > "$root/menu"
  grep -q 'Download and enable CUDA (1087.6 MiB)' "$root/menu"
  test ! -e "$active"
  cmp "$CUDA_FIXTURE_TRANSFER_LOG" "$root/previous-transfers"
fi

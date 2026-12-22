#!/usr/bin/env bash
set -euo pipefail
binary=$(realpath "$1")
helper=$(realpath "$2")
driver_dir=$(dirname "$(realpath "$3")")
source=$(realpath "$4")
version=$5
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

mkdir -p "$root/install" "$root/bin" "$root/stage/lib" "$root/stage/licenses"
cp "$binary" "$root/install/tinto"
export LD_LIBRARY_PATH="$(dirname "$binary")/../bin:$driver_dir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export PATH="$root/bin:$PATH"
export TINTO_HOME="$root/data with spaces"
export CUDA_FIXTURE_ASSETS="$root/assets"
export CUDA_FIXTURE_TRANSFER_LOG="$root/transfers"
export CUDA_FIXTURE_VERSION="$version"
tinto="$root/install/tinto"
active="$TINTO_HOME/cuda/$version/linux-x86_64/active"

cat > "$root/install/tinto-cuda-probe" <<'HELPER'
#!/bin/sh
case ${1:-} in
  --hardware) exit "${CUDA_FIXTURE_HARDWARE:-0}" ;;
  --module-dir)
    test "${CUDA_FIXTURE_REJECT:-0}" = 0 &&
      test -s "$2/libggml-cuda.so" &&
      test -s "$2/libcudart.so.13" &&
      test -s "$2/libcublas.so.13" &&
      test -s "$2/libcublasLt.so.13" ;;
  *) exit 1 ;;
esac
HELPER

cat > "$root/bin/curl" <<'CURL'
#!/usr/bin/env bash
set -eu
if [[ $1 == --version ]]; then exit 0; fi
while [[ $1 != --output ]]; do shift; done
output=$2
url=$3
prefix="https://github.com/mochapulse/tinto-transcribe-tool/releases/download/cuda-v$CUDA_FIXTURE_VERSION/"
[[ $url == "$prefix"* ]]
name=${url#"$prefix"}
printf '%s\n' "$name" >> "$CUDA_FIXTURE_TRANSFER_LOG"
if [[ $name == *libggml-cuda.so && ${CUDA_FIXTURE_INTERRUPTED:-0} == 1 ]]; then
  head -c 2 "$CUDA_FIXTURE_ASSETS/$name" > "$output"
  exit 1
fi
if [[ $name == *libggml-cuda.so && -f $output && ${CUDA_FIXTURE_EXPECT_PARTIAL:-0} == 1 ]]; then
  test "$(cat "$output")" = li
fi
cp "$CUDA_FIXTURE_ASSETS/$name" "$output"
CURL
chmod +x "$root/bin/curl" "$root/install/tinto-cuda-probe"

for name in libggml-cuda.so libcudart.so.13 libcublas.so.13 libcublasLt.so.13; do
  printf '%s\n' "$name" > "$root/stage/lib/$name"
done
for name in NVIDIA-CUDA-RUNTIME-LICENSE.txt NVIDIA-CUBLAS-LICENSE.txt; do
  printf '%s\n' "$name" > "$root/stage/licenses/$name"
done
cmake -DSTAGE="$root/stage" -DOUTPUT="$CUDA_FIXTURE_ASSETS" -DPLATFORM=linux-x86_64 \
  -P "$source/install/prepare-cuda-addon.cmake"

CUDA_FIXTURE_HARDWARE=3 check_exit 1 "$tinto" init --cuda
test ! -e "$CUDA_FIXTURE_TRANSFER_LOG"
"$tinto" init -n --json | grep -q '"decision_source"'
test ! -e "$CUDA_FIXTURE_TRANSFER_LOG"
printf 'profile sentinel\n' > "$TINTO_HOME/profile.json"
mkdir -p "$TINTO_HOME/jobs/example" "$TINTO_HOME/models"
printf 'job sentinel\n' > "$TINTO_HOME/jobs/example/keep"
printf 'model sentinel\n' > "$TINTO_HOME/models/keep"

manifest="$CUDA_FIXTURE_ASSETS/tinto-cuda-linux-x86_64-manifest.json"
cp "$manifest" "$root/manifest"
sed -i "s/\"$version\"/\"0.0.0\"/" "$manifest"
check_exit 1 "$tinto" init --cuda
test ! -e "$active"
cp "$root/manifest" "$manifest"

CUDA_FIXTURE_INTERRUPTED=1 check_exit 1 "$tinto" init --cuda
test ! -e "$active"
CUDA_FIXTURE_EXPECT_PARTIAL=1 CUDA_FIXTURE_REJECT=1 check_exit 1 "$tinto" init --cuda
test ! -e "$active"

payload="$CUDA_FIXTURE_ASSETS/tinto-cuda-linux-x86_64-libggml-cuda.so"
mv "$payload" "$root/backend"
printf 'wrong checksum\n' > "$payload"
rm "$TINTO_HOME/cuda/$version/linux-x86_64/download/libggml-cuda.so"
check_exit 1 "$tinto" init --cuda
test ! -e "$active"
mv "$root/backend" "$payload"

"$tinto" init --cuda --json > "$root/result"
grep -q '"available":true' "$root/result"
grep -q '"installed":true' "$root/result"
test -s "$active/NVIDIA-CUBLAS-LICENSE.txt"
test "$(cat "$TINTO_HOME/profile.json")" = 'profile sentinel'
test "$(cat "$TINTO_HOME/jobs/example/keep")" = 'job sentinel'
test "$(cat "$TINTO_HOME/models/keep")" = 'model sentinel'
cp "$CUDA_FIXTURE_TRANSFER_LOG" "$root/previous-transfers"
"$tinto" init --cuda
cmp "$CUDA_FIXTURE_TRANSFER_LOG" "$root/previous-transfers"

printf '{"jsonrpc":"2.0","id":1,"method":"cuda_setup","params":{}}\n' |
  "$tinto" serve | grep -q '"installed":true'

if command -v script >/dev/null; then
  rm -r "$active"
  printf '0\n' | script -qec "$tinto init" /dev/null > "$root/menu"
  grep -q 'Download and enable CUDA' "$root/menu"
  test ! -e "$active"
  printf '2\n0\n' | script -qec "$tinto init" /dev/null > "$root/menu"
  grep -q 'CUDA is ready' "$root/menu"
  test -s "$active/libggml-cuda.so"
fi

#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
stage="$tmp/stage with spaces"
cuda="$tmp/cuda with spaces"
mkdir -p "$stage/lib" "$cuda/lib"
touch "$stage/lib/libggml-cuda.so" "$stage/tinto-cuda-probe" "$cuda/LICENSE"
for name in libcudart.so.13 libcublas.so.13 libcublasLt.so.13; do
  printf '%s' "$name" > "$cuda/lib/$name"
done
"$root/install/package-cuda.sh" "$stage" "$cuda"
for name in libcudart.so.13 libcublas.so.13 libcublasLt.so.13; do
  cmp "$stage/lib/$name" "$cuda/lib/$name"
done
cmp "$stage/licenses/NVIDIA-CUDA-LICENSE.txt" "$cuda/LICENSE"
rm "$cuda/lib/libcublas.so.13"
if "$root/install/package-cuda.sh" "$stage" "$cuda" 2>/dev/null; then
  echo 'Missing CUDA library was accepted' >&2
  exit 1
fi

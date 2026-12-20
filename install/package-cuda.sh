#!/usr/bin/env bash
# Bundle only NVIDIA CUDA runtime libraries needed by the optional ggml backend.
set -euo pipefail
if [[ $# != 2 ]]; then
  echo 'Usage: package-cuda.sh <staged-tinto-directory> <cuda-toolkit-directory>' >&2
  exit 2
fi
stage=$1
cuda=$2
[[ -f "$stage/lib/libggml-cuda.so" ]] || { echo 'Missing staged CUDA backend' >&2; exit 1; }
[[ -f "$stage/tinto-cuda-probe" ]] || { echo 'Missing CUDA probe' >&2; exit 1; }
[[ -f "$cuda/LICENSE" ]] || { echo 'Missing CUDA toolkit license' >&2; exit 1; }
for library in libcudart.so.13 libcublas.so.13 libcublasLt.so.13; do
  [[ -f "$cuda/lib/$library" ]] || { echo "Missing CUDA runtime: $library" >&2; exit 1; }
  cp -L "$cuda/lib/$library" "$stage/lib/$library"
done
mkdir -p "$stage/licenses"
cp "$cuda/LICENSE" "$stage/licenses/NVIDIA-CUDA-LICENSE.txt"

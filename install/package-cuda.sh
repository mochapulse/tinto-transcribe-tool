#!/usr/bin/env bash
# Bundle only NVIDIA CUDA runtime libraries needed by the optional ggml backend.
set -euo pipefail
if [[ $# != 2 ]]; then
  echo 'Usage: package-cuda.sh <staged-tinto-directory> <cuda-toolkit-directory>' >&2
  exit 2
fi
stage=$1
cuda=$2
[[ -f "$stage/lib/libggml-cuda.so" && -s "$stage/lib/libggml-cuda.so" ]] || { echo 'Missing staged CUDA backend' >&2; exit 1; }
[[ -f "$stage/tinto-cuda-probe" && -s "$stage/tinto-cuda-probe" ]] || { echo 'Missing CUDA probe' >&2; exit 1; }
mkdir -p "$stage/licenses"
for notice in NVIDIA-CUDA-RUNTIME-LICENSE.txt NVIDIA-CUBLAS-LICENSE.txt; do
  [[ -f "$cuda/licenses/$notice" && -s "$cuda/licenses/$notice" ]] || { echo "Missing CUDA license: $notice" >&2; exit 1; }
  cp "$cuda/licenses/$notice" "$stage/licenses/$notice"
done
for library in libcudart.so.13 libcublas.so.13 libcublasLt.so.13; do
  [[ -f "$cuda/lib/$library" && -s "$cuda/lib/$library" ]] || { echo "Missing CUDA runtime: $library" >&2; exit 1; }
  cp -L "$cuda/lib/$library" "$stage/lib/$library"
done

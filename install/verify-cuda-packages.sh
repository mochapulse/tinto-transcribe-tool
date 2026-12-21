#!/usr/bin/env bash
# Check the exact paths and file types in the release packages before publication.
set -euo pipefail
export LC_ALL=C
if [[ $# != 2 ]]; then
  echo 'Usage: verify-cuda-packages.sh <linux-tar.gz> <windows.zip>' >&2
  exit 2
fi

require_members() {
  local members=$1 package=$2 path
  shift 2
  for path in "$@"; do
    if [[ $(grep -Fxc -- "$path" <<< "$members") != 1 ]]; then
      echo "Missing or invalid CUDA file in $package: $path" >&2
      return 1
    fi
  done
}

linux_members=$(tar -tvzf "$1" | awk '$1 ~ /^-/ && $3 > 0 { print $NF }')
windows_members=$(unzip -Z -l "$2" | awk '$1 ~ /^-/ && $4 > 0 { print $NF }')

require_members "$linux_members" "$1" \
  ./tinto-cuda-probe \
  ./lib/libggml-cuda.so ./lib/libcudart.so.13 ./lib/libcublas.so.13 ./lib/libcublasLt.so.13 \
  ./licenses/NVIDIA-CUDA-RUNTIME-LICENSE.txt ./licenses/NVIDIA-CUBLAS-LICENSE.txt
require_members "$windows_members" "$2" \
  tinto-cuda-probe.exe ggml-cuda.dll cudart64_13.dll cublas64_13.dll cublasLt64_13.dll \
  licenses/NVIDIA-CUDA-RUNTIME-LICENSE.txt licenses/NVIDIA-CUBLAS-LICENSE.txt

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

# Strip only the listing metadata. A filename containing spaces must never
# impersonate a different member through its last word.
linux_members=$(tar --quoting-style=escape -tvzf "$1" | awk '
  $1 ~ /^-/ && $3 > 0 {
    for (i = 0; i < 4; i++) sub(/^[^[:space:]]+[[:space:]]+/, "")
    sub(/^[^[:space:]]+[[:space:]]/, "")
    print
  }')
windows_members=$(unzip -Z -l "$2" | awk '
  $1 ~ /^-/ && $4 > 0 {
    for (i = 0; i < 8; i++) sub(/^[^[:space:]]+[[:space:]]+/, "")
    sub(/^[^[:space:]]+[[:space:]]/, "")
    # Compress-Archive on Windows can write backslashes into the central directory.
    gsub(/\\/, "/")
    print
  }')

require_members "$linux_members" "$1" \
  ./tinto-cuda-probe \
  ./lib/libggml-cuda.so ./lib/libcudart.so.13 ./lib/libcublas.so.13 ./lib/libcublasLt.so.13 \
  ./licenses/NVIDIA-CUDA-RUNTIME-LICENSE.txt ./licenses/NVIDIA-CUBLAS-LICENSE.txt
require_members "$windows_members" "$2" \
  tinto-cuda-probe.exe ggml-cuda.dll cudart64_13.dll cublas64_13.dll cublasLt64_13.dll \
  licenses/NVIDIA-CUDA-RUNTIME-LICENSE.txt licenses/NVIDIA-CUBLAS-LICENSE.txt

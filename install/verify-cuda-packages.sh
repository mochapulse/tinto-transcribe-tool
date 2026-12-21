#!/usr/bin/env bash
# Check the exact paths and file types in the release packages before publication.
set -euo pipefail
export LC_ALL=C
if [[ $# != 2 ]]; then
  echo 'Usage: verify-cuda-packages.sh <linux-tar.gz> <windows.zip>' >&2
  exit 2
fi

require_members() {
  local names=$1 members=$2 package=$3 platform=$4 path extracted
  shift 4
  for path in "$@"; do
    extracted=${path#./}
    if [[ $platform == windows ]]; then extracted=${extracted,,}; fi
    if [[ $(grep -Fxc -- "$extracted" <<< "$names") != 1 ||
          $(grep -Fxc -- "$path" <<< "$members") != 1 ]]; then
      echo "Missing, duplicate or invalid CUDA file in $package: $path" >&2
      return 1
    fi
  done
}

# Count every member at the required extraction path, including invalid types,
# empty files and aliases. Windows also treats letter case as insignificant.
extraction_names() {
  awk -v windows="$1" '{
    if (windows) gsub(/\\/, "/")
    n = split($0, parts, "/")
    path = ""
    for (i = 1; i <= n; i++) {
      if (parts[i] == "" || parts[i] == ".") continue
      if (windows) sub(/[. ]+$/, "", parts[i])
      path = path (path == "" ? "" : "/") parts[i]
    }
    print windows ? tolower(path) : path
  }'
}
linux_names=$(tar --quoting-style=escape -tzf "$1" | extraction_names 0)
windows_names=$(unzip -Z1 "$2" | extraction_names 1)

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

require_members "$linux_names" "$linux_members" "$1" linux \
  ./tinto-cuda-probe \
  ./lib/libggml-cuda.so ./lib/libcudart.so.13 ./lib/libcublas.so.13 ./lib/libcublasLt.so.13 \
  ./licenses/NVIDIA-CUDA-RUNTIME-LICENSE.txt ./licenses/NVIDIA-CUBLAS-LICENSE.txt
require_members "$windows_names" "$windows_members" "$2" windows \
  tinto-cuda-probe.exe ggml-cuda.dll cudart64_13.dll cublas64_13.dll cublasLt64_13.dll \
  licenses/NVIDIA-CUDA-RUNTIME-LICENSE.txt licenses/NVIDIA-CUBLAS-LICENSE.txt

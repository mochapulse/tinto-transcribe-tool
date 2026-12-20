#!/usr/bin/env bash
# Fetch unmodified NVIDIA CUDA 13 runtime components and verify pinned archives.
set -euo pipefail
if [[ $# != 1 ]]; then echo 'Usage: fetch-cuda-runtime.sh <destination>' >&2; exit 2; fi
dest=$1
mkdir -p "$dest"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
base=https://developer.download.nvidia.com/compute/cuda/redist
fetch() {
  local path=$1 hash=$2 archive="$tmp/archive.tar.xz"
  curl --fail --location --retry 3 "$base/$path" --output "$archive"
  printf '%s  %s\n' "$hash" "$archive" | sha256sum --check --status
  tar -xJf "$archive" -C "$dest" --strip-components=1
}
fetch cuda_cudart/linux-x86_64/cuda_cudart-linux-x86_64-13.1.80-archive.tar.xz b626f4790f46bc9324a1047f2fbcc9a42bc4a722b053056e61cc00da54ad6f32
fetch libcublas/linux-x86_64/libcublas-linux-x86_64-13.2.1.1-archive.tar.xz b1cde2e14d1547f575f61f9b90dc91e9b80991d114971d50d535dd8bd72b5466

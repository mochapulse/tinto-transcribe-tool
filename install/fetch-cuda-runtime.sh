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
  local path=$1 hash=$2 notice=${3:-} archive="$tmp/archive.tar.xz"
  curl --fail --location --retry 3 "$base/$path" --output "$archive"
  printf '%s  %s\n' "$hash" "$archive" | sha256sum --check --status
  if [[ -n "$notice" ]]; then
    local archive_root=${path##*/}
    mkdir -p "$dest/licenses"
    tar -xJOf "$archive" "${archive_root%.tar.xz}/LICENSE" > "$dest/licenses/$notice"
    test -s "$dest/licenses/$notice"
  fi
  tar -xJf "$archive" -C "$dest" --strip-components=1
}
fetch cuda_cudart/linux-x86_64/cuda_cudart-linux-x86_64-13.1.80-archive.tar.xz b626f4790f46bc9324a1047f2fbcc9a42bc4a722b053056e61cc00da54ad6f32 NVIDIA-CUDA-RUNTIME-LICENSE.txt
fetch libcublas/linux-x86_64/libcublas-linux-x86_64-13.2.1.1-archive.tar.xz b1cde2e14d1547f575f61f9b90dc91e9b80991d114971d50d535dd8bd72b5466 NVIDIA-CUBLAS-LICENSE.txt
if [[ ${TINTO_CUDA_BUILD_TOOLKIT:-0} == 1 ]]; then
  fetch cuda_nvcc/linux-x86_64/cuda_nvcc-linux-x86_64-13.1.115-archive.tar.xz 858a74e6caa36fc9b4fa1ec5e8d38f568ab8046ef93dca9ba8b3f01dee09f30d
  fetch cuda_crt/linux-x86_64/cuda_crt-linux-x86_64-13.1.115-archive.tar.xz e2861bbc6400815be6689cdc84afddfedc51103189888c8e51a2e9543e55a5b3
  fetch cuda_cccl/linux-x86_64/cuda_cccl-linux-x86_64-13.1.115-archive.tar.xz b0fff2704e59d4e6f6f4b7b5b64f96a7bf86760a5696fd6cb6936f8f9cd92d4c
  fetch libnvvm/linux-x86_64/libnvvm-linux-x86_64-13.1.115-archive.tar.xz 9038a2bf1237d9decdf99d90c4b43639536c9dbe4b3a40d1e6add5413a02096f
  ln -sfn lib "$dest/lib64"
fi
